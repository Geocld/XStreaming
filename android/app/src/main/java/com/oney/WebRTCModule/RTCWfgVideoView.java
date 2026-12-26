package com.oney.WebRTCModule;

import android.annotation.SuppressLint;
import android.app.Activity;
import android.content.Context;
import android.graphics.Color;
import android.graphics.Point;
import android.graphics.SurfaceTexture;
import android.hardware.HardwareBuffer;
import android.media.Image;
import android.media.ImageReader;
import android.opengl.GLES20;
import android.os.Build;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.util.Log;
import android.view.Display;
import android.view.Surface;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowManager;

import androidx.core.view.ViewCompat;
import androidx.media3.common.util.UnstableApi;

import com.facebook.react.bridge.ReactContext;
import com.facebook.react.modules.core.DeviceEventManagerModule;
import com.xstreaming.framegen.DecodedTime;
import com.xstreaming.framegen.FrameCadence;
import com.xstreaming.framegen.FrameClock;
import com.xstreaming.framegen.FrameGenExportProcessor;
import com.xstreaming.framegen.FrameGenLog;
import com.xstreaming.framegen.FrameMultiplier;
import com.xstreaming.framegen.FrameTimeline;
import com.xstreaming.framegen.WfgInput;
import com.xstreaming.fsr.FsrVideoProcessor;
import com.xstreaming.gl.VideoProcessingGLSurfaceView;
import com.xstreaming.wfg.WfgNativeBridge;
import com.xstreaming.wfg.WfgProfile;
import com.xstreaming.wfg.WfgRuntime;
import com.xstreaming.wfg.WfgStatsModule;

import org.webrtc.EglBase;
import org.webrtc.MediaStream;
import org.webrtc.RendererCommon;
import org.webrtc.SurfaceViewRenderer;
import org.webrtc.VideoFrame;
import org.webrtc.VideoSink;
import org.webrtc.VideoTrack;

import java.lang.reflect.Field;
import java.lang.reflect.InvocationHandler;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.lang.reflect.Proxy;
import java.util.ArrayDeque;
import java.util.Objects;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

@UnstableApi
public final class RTCWfgVideoView extends ViewGroup {
    public enum FlowProfile { BALANCE, FAST }

    private static final String TAG = "RTCWfgVideoView";
    private static final int EXPORT_QUEUE_DEPTH = 3;
    private static final int EXPORT_BACKLOG_KEEP_FRAMES = 2;
    private static final long DISPLAY_MONITOR_INTERVAL_MS = 500L;
    private static final long DISPLAY_STALL_FALLBACK_MS = 1500L;
    private static final int DISPLAY_RECOVERY_PROGRESS_SAMPLES = 3;
    private static final ExecutorService WFG_WORKER = Executors.newSingleThreadExecutor();
    private static final Object EGL_LAYOUT_ASPECT_REFLECTION_LOCK = new Object();
    private static Field surfaceViewRendererEglRendererField;
    private static Method eglRendererSetLayoutAspectRatioMethod;
    private static boolean eglLayoutAspectReflectionReady;

    private final Object layoutLock = new Object();
    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private final SurfaceViewRenderer renderer;
    private final FrameGenExportProcessor exportProcessor;
    private final FsrVideoProcessor outputProcessor;
    private final VideoProcessingGLSurfaceView outputView;

    private FlowProfile flowProfile = FlowProfile.BALANCE;
    private RendererCommon.ScalingType scalingType = RendererCommon.ScalingType.SCALE_ASPECT_FIT;
    private VideoTrack videoTrack;
    private String streamURL;
    private boolean rendererAttached;
    private boolean usingPlainRenderer;
    private volatile boolean bypass;
    private volatile int requestedFps;
    private final TimedTexture.Stamp stamp = new TimedTexture.Stamp();
    private final VideoSink timedSink = this::renderFrame;
    private final FrameClock frameClock = new FrameClock();
    private final WfgInput input = new WfgInput();
    private volatile FrameTimeline exportTimeline;
    private int frameWidth;
    private int frameHeight;
    private int frameRotation;

    private volatile boolean wfgActive;
    private volatile boolean bootstrapInProgress;
    private volatile boolean nativeContextOwned;
    private boolean wfgUnavailable;
    private volatile boolean wfgDisplayActive;
    private boolean exportProcessorInitialized;
    private boolean displayMonitorScheduled;
    private boolean eglLayoutAspectReflectionFailed;
    private volatile int session;
    private long lastObservedPostedFrameCount;
    private long lastPostedFrameProgressMs;
    private long lastStatsLogMs;
    private boolean outputStalled;
    private int outputRecoveryProgressSamples;
    private Window refreshWindow;
    private float previousWindowRate;
    private float requestedWindowRate;
    private int requestedModeId;

    private Object drawerProxy;
    private Object fallbackDrawer;
    private ImageReader inputReader;
    private HandlerThread inputThread;
    private Handler inputHandler;
    private volatile Surface pendingExportSurface;
    private int pendingExportWidth;
    private int pendingExportHeight;

    private SurfaceTexture outputSurfaceTexture;
    private Surface outputSurface;
    private int outputSurfaceWidth;
    private int outputSurfaceHeight;
    private boolean outputSurfaceReady;

    private final Runnable displayMonitor = () -> {
        displayMonitorScheduled = false;
        monitorDisplay();
    };

    public RTCWfgVideoView(Context context) {
        super(context);
        FrameGenLog.init(context);
        exportProcessor = new FrameGenExportProcessor(context.getApplicationContext());

        renderer = new SurfaceViewRenderer(context);
        renderer.setBackgroundColor(Color.BLACK);
        addView(renderer);

        outputProcessor = new FsrVideoProcessor(context.getApplicationContext());
        outputProcessor.setFsrEnabled(false);
        outputView = new VideoProcessingGLSurfaceView(
                context, false, true, outputProcessor,
                new VideoProcessingGLSurfaceView.SurfaceListener() {
                    @Override
                    public void onInputSurfaceAvailable(SurfaceTexture surfaceTexture) {
                        attachOutputSurface(surfaceTexture);
                    }

                    @Override
                    public void onInputSurfaceDestroyed() {
                        detachOutputSurface();
                    }
                }
        );
        addView(outputView);
    }

    // Enhancement belongs to the final display output; WFG input textures stay untouched.
    public void setFsrEnabled(boolean enabled) {
        outputProcessor.setFsrEnabled(enabled);
    }

    public void setFsrSharpness(float sharpness) {
        outputProcessor.setSharpness(sharpness / 10f);
    }

    public void setEnhancementMode(String mode) {
        outputProcessor.setEnhancementMode(mode);
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        wfgUnavailable = false;
        updateWindowRefreshRate();
        outputView.onResume();
        attachRenderer();
    }

    @Override
    protected void onDetachedFromWindow() {
        teardownWfg("view_detached");
        restoreWindowRefreshRate();
        detachRenderer();
        outputView.onPause();
        super.onDetachedFromWindow();
    }

    @Override
    protected void onLayout(boolean changed, int left, int top, int right, int bottom) {
        int width = right - left;
        int height = bottom - top;
        int videoWidth;
        int videoHeight;
        int rotation;
        RendererCommon.ScalingType fit;
        synchronized (layoutLock) {
            videoWidth = frameWidth;
            videoHeight = frameHeight;
            rotation = frameRotation;
            fit = scalingType;
        }

        int childLeft = 0;
        int childTop = 0;
        int childRight = Math.max(0, width);
        int childBottom = Math.max(0, height);
        if (width > 0 && height > 0 && videoWidth > 0 && videoHeight > 0) {
            float aspect = rotation % 180 == 0
                    ? videoWidth / (float) videoHeight
                    : videoHeight / (float) videoWidth;
            Point size = RendererCommon.getDisplaySize(fit, aspect, width, height);
            childLeft = (width - size.x) / 2;
            childTop = (height - size.y) / 2;
            childRight = childLeft + size.x;
            childBottom = childTop + size.y;
        }
        if (wfgDisplayActive) {
            // Both children are SurfaceViews. Resizing one from fullscreen to 1x1 while growing
            // the other from 1x1 to fullscreen recreates two independent BufferQueues and leaves
            // a visible compositor gap. Keep both surfaces at their final size and hand display
            // ownership over with alpha only, which SurfaceView supports on WFG's Android Q+
            // runtime. The hidden WebRTC surface also retains its last frame for instant fallback.
            renderer.setAlpha(0f);
            outputView.setAlpha(1f);
        } else {
            outputView.setAlpha(0f);
            renderer.setAlpha(1f);
        }
        renderer.layout(childLeft, childTop, childRight, childBottom);
        outputView.layout(childLeft, childTop, childRight, childBottom);
        applyRendererLayoutAspectRatio(childRight - childLeft, childBottom - childTop);
    }

    public void setMirror(boolean mirror) { renderer.setMirror(mirror); }

    public void setObjectFit(String objectFit) {
        scalingType = "cover".equals(objectFit)
                ? RendererCommon.ScalingType.SCALE_ASPECT_FILL
                : RendererCommon.ScalingType.SCALE_ASPECT_FIT;
        renderer.setScalingType(scalingType);
        requestRendererLayout();
    }

    public void setVideoFormat(String videoFormat) {
        // First WFG version preserves the existing fit/cover behavior.
    }

    public void setStreamURL(String value) {
        if (Objects.equals(streamURL, value)) return;
        if (wfgActive || bootstrapInProgress || nativeContextOwned) teardownWfg("stream_changed");
        VideoTrack nextTrack = findVideoTrack(value);
        detachRenderer();
        streamURL = value;
        videoTrack = nextTrack;
        attachRenderer();
    }

    public void setZOrder(int zOrder) {
        renderer.setZOrderMediaOverlay(zOrder == 1);
        renderer.setZOrderOnTop(zOrder == 2);
    }

    public void setFlowProfile(String value) {
        FlowProfile next = "fast".equals(value) ? FlowProfile.FAST : FlowProfile.BALANCE;
        if (flowProfile == next) return;
        flowProfile = next;
        if (wfgActive || bootstrapInProgress) {
            int width = frameWidth;
            int height = frameHeight;
            teardownWfg("profile_changed");
            maybeStartWfg(width, height);
        }
    }

    public FlowProfile getFlowProfile() { return flowProfile; }

    public void setBypass(boolean value) {
        if (bypass == value) return;
        bypass = value;
        if (value) {
            restoreWindowRefreshRate();
            WfgStatsModule.reportState("bypass", "");
            teardownWfg("bypass");
        } else if (usingPlainRenderer) {
            // Bypass changes do not install a new drawer on a plain renderer.
            reportRendererFailure("WFG EGL drawer");
        } else {
            wfgUnavailable = false;
            updateWindowRefreshRate();
            WfgStatsModule.reportState("active", "preparing");
            maybeStartWfg(frameWidth, frameHeight);
        }
    }

    public boolean isBypass() { return bypass; }

    public void setVideoFps(int value) {
        requestedFps = value == 30 || value == 60 ? value : 0;
    }

    private void renderFrame(VideoFrame frame) {
        VideoFrame.Buffer buffer = frame.getBuffer();
        if (buffer instanceof VideoFrame.TextureBuffer
                && ((VideoFrame.TextureBuffer) buffer).getType() == VideoFrame.TextureBuffer.Type.OES) {
            TimedTexture texture = new TimedTexture((VideoFrame.TextureBuffer) buffer,
                    DecodedTime.resolve(buffer, frame.getTimestampNs()), stamp);
            renderer.onFrame(new VideoFrame(texture, frame.getRotation(), frame.getTimestampNs()));
        } else {
            renderer.onFrame(frame);
        }
    }

    private VideoTrack findVideoTrack(String value) {
        if (value == null) return null;
        ReactContext reactContext = (ReactContext) getContext();
        WebRTCModule module = reactContext.getNativeModule(WebRTCModule.class);
        MediaStream stream = module.getStreamForReactTag(value);
        return stream == null || stream.videoTracks.isEmpty() ? null : stream.videoTracks.get(0);
    }

    private void attachRenderer() {
        if (rendererAttached || videoTrack == null || !ViewCompat.isAttachedToWindow(this)) return;
        wfgUnavailable = false;
        usingPlainRenderer = false;
        EglBase.Context eglContext = EglUtils.getRootEglBaseContext();
        if (eglContext == null) {
            Log.e(TAG, "Root EGL context unavailable");
            reportRendererFailure("WFG EGL context");
            return;
        }
        RendererCommon.RendererEvents events = new RendererCommon.RendererEvents() {
            @Override
            public void onFirstFrameRendered() {
                post(() -> renderer.setBackgroundColor(Color.TRANSPARENT));
            }

            @Override
            public void onFrameResolutionChanged(int width, int height, int rotation) {
                boolean sizeChanged;
                synchronized (layoutLock) {
                    sizeChanged = frameWidth > 0 && frameHeight > 0
                            && (frameWidth != width || frameHeight != height);
                    frameWidth = width;
                    frameHeight = height;
                    frameRotation = rotation;
                }
                outputView.setFrameInputSize(width, height);
                updateOutputSurfaceSize(width, height);
                post(() -> {
                    if (sizeChanged && (wfgActive || bootstrapInProgress)) {
                        teardownWfg("resolution_changed");
                    }
                    requestRendererLayout();
                    maybeStartWfg(width, height);
                });
            }
        };
        try {
            usingPlainRenderer = !FrameGenRenderer.initialize(renderer, eglContext, events,
                    () -> initRendererWithWfgDrawer(eglContext, events), this::releaseDrawerResources);
        } catch (RuntimeException | LinkageError error) {
            Log.e(TAG, "WFG renderer initialization failed", error);
            reportRendererFailure("WFG WebRTC EGL · " + error.getClass().getSimpleName());
            return;
        }
        DecodedTime.attach();
        VideoTrack track = videoTrack;
        ThreadUtils.runOnExecutor(() -> track.addSink(timedSink));
        rendererAttached = true;
        if (usingPlainRenderer) {
            reportRendererFailure("WFG EGL drawer");
            FrameGenLog.w(TAG, "WFG drawer unavailable; using WebRTC renderer");
        }
    }

    private void reportRendererFailure(String reason) {
        wfgUnavailable = true;
        restoreWindowRefreshRate();
        setWfgDisplayActive(false);
        WfgStatsModule.reportProfile(flowProfile == FlowProfile.FAST ? WfgProfile.FAST : WfgProfile.BALANCE);
        WfgStatsModule.reportState("failed", reason);
        if (usingPlainRenderer && !bypass && getContext() instanceof ReactContext) {
            ReactContext context = (ReactContext) getContext();
            if (context.hasActiveCatalystInstance()) {
                context.getJSModule(DeviceEventManagerModule.RCTDeviceEventEmitter.class)
                        .emit("XStreamingLsfgUnavailable", reason);
            }
        }
    }

    private void detachRenderer() {
        if (!rendererAttached) return;
        if (videoTrack != null) {
            VideoTrack track = videoTrack;
            ThreadUtils.runOnExecutor(() -> {
                try { track.removeSink(timedSink); } catch (Throwable ignored) { }
            });
        }
        renderer.release();
        DecodedTime.detach();
        releaseDrawerResources();
        rendererAttached = false;
        usingPlainRenderer = false;
    }

    private boolean initRendererWithWfgDrawer(EglBase.Context sharedContext,
                                               RendererCommon.RendererEvents events)
            throws ClassNotFoundException, InvocationTargetException, IllegalAccessException {
        Object drawer = getOrCreateDrawerProxy();
        if (drawer == null) return false;
        Class<?> glDrawerClass = Class.forName("org.webrtc.RendererCommon$GlDrawer");
        for (Method method : SurfaceViewRenderer.class.getMethods()) {
            if (!"init".equals(method.getName())) continue;
            Class<?>[] params = method.getParameterTypes();
            if (params.length == 4 && params[0] == EglBase.Context.class
                    && params[1] == RendererCommon.RendererEvents.class
                    && params[2] == int[].class && params[3].isAssignableFrom(glDrawerClass)) {
                method.invoke(renderer, sharedContext, events, FrameGenRenderer.exportConfig(), drawer);
                return true;
            }
            if (params.length == 3 && params[0] == EglBase.Context.class
                    && params[1] == RendererCommon.RendererEvents.class
                    && params[2].isAssignableFrom(glDrawerClass)) {
                method.invoke(renderer, sharedContext, events, drawer);
                return true;
            }
        }
        return false;
    }

    private Object getOrCreateDrawerProxy() {
        if (drawerProxy != null) return drawerProxy;
        try {
            Class<?> drawerClass = Class.forName("org.webrtc.RendererCommon$GlDrawer");
            drawerProxy = Proxy.newProxyInstance(drawerClass.getClassLoader(),
                    new Class<?>[]{drawerClass}, new WfgDrawerInvocationHandler());
            return drawerProxy;
        } catch (ClassNotFoundException error) {
            return null;
        }
    }

    private final class WfgDrawerInvocationHandler implements InvocationHandler {
        private final float[] identityMatrix = new float[]{
                1f, 0f, 0f, 0f, 0f, 1f, 0f, 0f,
                0f, 0f, 1f, 0f, 0f, 0f, 0f, 1f,
        };

        @Override
        public Object invoke(Object proxy, Method method, Object[] args) {
            String name = method.getName();
            if ("drawOes".equals(name)) {
                drawOes(args);
                return null;
            }
            if ("drawRgb".equals(name) || "drawYuv".equals(name)) {
                invokeFallbackDrawer(name, args);
                return null;
            }
            if ("release".equals(name)) {
                releaseDrawerResources();
                return null;
            }
            if ("toString".equals(name)) return "RTCWfgGlDrawer";
            if ("hashCode".equals(name)) return System.identityHashCode(proxy);
            if ("equals".equals(name)) return proxy == (args != null && args.length > 0 ? args[0] : null);
            return null;
        }

        private void drawOes(Object[] args) {
            int textureId = intArg(args, 0, 0);
            float[] matrix = args != null && args.length > 1 && args[1] instanceof float[]
                    ? (float[]) args[1] : identityMatrix;
            int width = intArg(args, 2, 0);
            int height = intArg(args, 3, 0);
            int viewportX = intArg(args, 4, 0);
            int viewportY = intArg(args, 5, 0);
            int viewportWidth = intArg(args, 6, width);
            int viewportHeight = intArg(args, 7, height);
            maybeStartWfg(width, height);
            attachPendingExportSurfaceOnGlThread();
            boolean exported = false;
            FrameTimeline timeline = exportTimeline;
            if (textureId != 0 && width > 0 && height > 0 && wfgActive && !bypass
                    && timeline != null && pendingExportSurface == null) {
                try {
                    ensureExportProcessorInitialized();
                    long drawNs = System.nanoTime();
                    long timeNs = frameClock.sample(stamp.take(), drawNs);
                    int mode = requestedFps;
                    if (input.begin(timeline, mode, timeNs)) exportProcessor.resetCadence();
                    FrameCadence cadence = mode == 0
                            ? exportProcessor.observeCadence(textureId, matrix, timeNs, width, height)
                            : null;
                    int detected = cadence == null ? 0 : cadence.fps();
                    WfgStatsModule.reportInput(mode, detected);
                    // Observe all decoded frames, but only export real game ticks. WFG
                    // generates one midpoint for every pair it receives.
                    if (input.submit(drawNs / 1000L, timeNs, cadence, wfgDisplayActive)) {
                        exported = exportProcessor.draw(textureId, drawNs / 1000L, width, height, matrix);
                    } else {
                        exported = true;
                    }
                } catch (Throwable error) {
                    FrameGenLog.w(TAG, "WFG frame export failed", error);
                }
            }
            if (!exported || !wfgDisplayActive) {
                if (viewportWidth > 0 && viewportHeight > 0) {
                    GLES20.glViewport(viewportX, viewportY, viewportWidth, viewportHeight);
                }
                invokeFallbackDrawer("drawOes", args);
            }
        }

        private int intArg(Object[] args, int index, int fallback) {
            if (args == null || index >= args.length || !(args[index] instanceof Number)) return fallback;
            return ((Number) args[index]).intValue();
        }
    }

    private synchronized void ensureExportProcessorInitialized() {
        if (exportProcessorInitialized) return;
        int major = 2;
        int minor = 0;
        String version = GLES20.glGetString(GLES20.GL_VERSION);
        if (version != null) {
            String[] parts = version.replace("OpenGL ES", "").trim().split("[ .]");
            major = parts.length > 0 ? parseInt(parts[0], 2) : 2;
            minor = parts.length > 1 ? parseInt(parts[1], 0) : 0;
        }
        String extensions = GLES20.glGetString(GLES20.GL_EXTENSIONS);
        exportProcessor.initialize(major, minor, extensions == null ? "" : extensions);
        exportProcessor.setFsrEnabled(false);
        exportProcessorInitialized = true;
    }

    private void maybeStartWfg(int width, int height) {
        if (Looper.myLooper() != Looper.getMainLooper()) {
            mainHandler.post(() -> maybeStartWfg(width, height));
            return;
        }
        if (!rendererAttached || bypass || wfgActive || wfgUnavailable || bootstrapInProgress || !outputSurfaceReady
                || width <= 0 || height <= 0 || !ViewCompat.isAttachedToWindow(this)) return;
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) {
            wfgUnavailable = true;
            WfgStatsModule.reportProfile(
                    flowProfile == FlowProfile.FAST ? WfgProfile.FAST : WfgProfile.BALANCE
            );
            WfgStatsModule.reportState("unsupported", "android_api");
            FrameGenLog.w(TAG, "WFG unsupported reason=android_api");
            return;
        }

        bootstrapInProgress = true;
        final int generation = ++session;
        final WfgProfile profile = flowProfile == FlowProfile.FAST ? WfgProfile.FAST : WfgProfile.BALANCE;
        WfgStatsModule.reportProfile(profile);
        WfgStatsModule.reportState("active", "preparing");
        updateWindowRefreshRate();
        final float targetRefreshRate = targetRefreshRate();
        final int targetFps = Math.max(1, Math.round(targetRefreshRate));
        FrameGenLog.milestone(TAG, "WFG requested backend="
                + (profile == WfgProfile.FAST ? "wfg_fast" : "wfg_balance")
                + " work=" + width + "x" + height
                + " inputFps=" + (requestedFps == 0 ? "auto" : requestedFps)
                + " targetHz=" + targetRefreshRate);
        WFG_WORKER.execute(() -> {
            int result = WfgRuntime.initContext(
                    width,
                    height,
                    profile,
                    targetFps,
                    targetRefreshRate
            );
            nativeContextOwned = result == WfgRuntime.OK;
            if (generation != session) {
                if (nativeContextOwned) WfgRuntime.destroyContext();
                nativeContextOwned = false;
                return;
            }
            mainHandler.post(() -> {
                if (generation != session) return;
                bootstrapInProgress = false;
                if (result != WfgRuntime.OK || !prepareInputReader(width, height)) {
                    wfgUnavailable = true;
                    restoreWindowRefreshRate();
                    String failureReason = readNativeFailureReason(
                            result == WfgRuntime.OK ? "input_reader" : "init_" + result
                    );
                    String failureState = result > 0 && result < WfgRuntime.ERROR_NATIVE_FAILURE
                            ? "unsupported"
                            : "failed";
                    WfgStatsModule.reportState(failureState, failureReason);
                    FrameGenLog.w(TAG, "WFG preparation failed rc=" + result
                            + " reason=" + failureReason);
                    teardownWfg("init_failed");
                    return;
                }
                wfgActive = true;
                WfgStatsModule.reportNativeContextReady(true);
                WfgStatsModule.reportState("active", "output_pending");
                bindNativeOutputSurface();
                setWfgDisplayActive(false);
                startDisplayMonitor();
                FrameGenLog.milestone(TAG, "WFG active " + width + "x" + height
                        + " flow=" + profile.flowShortSide() + " initRc=" + result);
            });
        });
    }

    private boolean prepareInputReader(int width, int height) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) return false;
        releaseInputReader();
        try {
            inputReader = FrameGenImageReader.create(width, height, EXPORT_QUEUE_DEPTH);
        } catch (RuntimeException | LinkageError error) {
            FrameGenLog.w(TAG, "WFG input reader creation failed", error);
            return false;
        }
        inputThread = new HandlerThread("xstreaming-wfg-input");
        inputThread.start();
        inputHandler = new Handler(inputThread.getLooper());
        FrameTimeline timeline = new FrameTimeline(EXPORT_QUEUE_DEPTH * 2);
        inputReader.setOnImageAvailableListener(reader -> {
            ArrayDeque<Image> pendingImages = new ArrayDeque<>(EXPORT_BACKLOG_KEEP_FRAMES);
            try {
                Image image;
                while ((image = reader.acquireNextImage()) != null) {
                    pendingImages.addLast(image);
                    if (pendingImages.size() > EXPORT_BACKLOG_KEEP_FRAMES) {
                        try (Image stale = pendingImages.removeFirst()) {
                            timeline.acquire(stale.getTimestamp());
                        }
                    }
                }
                while (!pendingImages.isEmpty()) {
                    try (Image pendingImage = pendingImages.removeFirst();
                         HardwareBuffer buffer = pendingImage.getHardwareBuffer()) {
                        FrameTimeline.Sample sample = timeline.acquire(pendingImage.getTimestamp());
                        if (sample == null || buffer == null || !wfgActive || timeline != exportTimeline) continue;
                        boolean accepted = WfgNativeBridge.pushFrame(
                                buffer,
                                sample.timestampNs,
                                sample.intervalNs
                        );
                        if (!accepted && WfgNativeBridge.isFailed()) {
                            mainHandler.post(this::handleNativeFailure);
                            break;
                        }
                    }
                }
            } catch (Throwable error) {
                FrameGenLog.w(TAG, "WFG input delivery failed", error);
                mainHandler.post(this::handleNativeFailure);
            } finally {
                while (!pendingImages.isEmpty()) {
                    pendingImages.removeFirst().close();
                }
            }
        }, inputHandler);
        Surface surface = inputReader.getSurface();
        if (surface == null) {
            releaseInputReader();
            return false;
        }
        pendingExportWidth = width;
        pendingExportHeight = height;
        pendingExportSurface = surface;
        exportTimeline = timeline;
        WfgStatsModule.reportInput(requestedFps, 0);
        return true;
    }

    private void releaseInputReader() {
        exportTimeline = null;
        pendingExportSurface = null;
        if (inputReader != null) {
            inputReader.close();
            inputReader = null;
        }
        if (inputThread != null) {
            inputThread.quitSafely();
            inputThread = null;
        }
        inputHandler = null;
    }

    private void attachPendingExportSurfaceOnGlThread() {
        Surface surface = pendingExportSurface;
        if (surface == null) return;
        exportProcessor.setExportSurface(surface, pendingExportWidth, pendingExportHeight);
        pendingExportSurface = null;
    }

    private void attachOutputSurface(SurfaceTexture surfaceTexture) {
        if (surfaceTexture == null) return;
        updateOutputSurfaceSize(Math.max(1, frameWidth), Math.max(1, frameHeight));
        if (outputSurface != null) outputSurface.release();
        outputSurfaceTexture = surfaceTexture;
        outputSurfaceTexture.setDefaultBufferSize(outputSurfaceWidth, outputSurfaceHeight);
        outputSurface = new Surface(surfaceTexture);
        outputSurfaceReady = outputSurface.isValid();
        if (wfgActive) bindNativeOutputSurface(); else maybeStartWfg(frameWidth, frameHeight);
    }

    private void detachOutputSurface() {
        outputSurfaceReady = false;
        outputSurfaceTexture = null;
        if (outputSurface != null) {
            outputSurface.release();
            outputSurface = null;
        }
        if (wfgActive) WfgNativeBridge.setOutputSurface(null, 0, 0);
    }

    private void updateOutputSurfaceSize(int width, int height) {
        outputSurfaceWidth = Math.max(1, width);
        outputSurfaceHeight = Math.max(1, height);
        outputView.setFrameInputSize(outputSurfaceWidth, outputSurfaceHeight);
        if (outputSurfaceTexture != null) {
            outputSurfaceTexture.setDefaultBufferSize(outputSurfaceWidth, outputSurfaceHeight);
        }
    }

    private void bindNativeOutputSurface() {
        if (wfgActive && outputSurface != null && outputSurface.isValid()) {
            try {
                requestOutputRefreshRate(outputView.getHolder().getSurface(), targetRefreshRate());
                WfgNativeBridge.setOutputSurface(outputSurface, outputSurfaceWidth, outputSurfaceHeight);
                FrameGenLog.milestone(
                        TAG,
                        "WFG output target refresh -> " + targetRefreshRate() + "Hz"
                );
            } catch (Throwable error) {
                handleNativeFailure();
            }
        }
    }

    private void startDisplayMonitor() {
        stopDisplayMonitor();
        lastObservedPostedFrameCount = readPostedFrameCount();
        lastPostedFrameProgressMs = System.currentTimeMillis();
        lastStatsLogMs = 0;
        outputStalled = false;
        outputRecoveryProgressSamples = 0;
        scheduleDisplayMonitor();
    }

    private void stopDisplayMonitor() {
        if (displayMonitorScheduled) {
            removeCallbacks(displayMonitor);
            displayMonitorScheduled = false;
        }
        lastObservedPostedFrameCount = 0;
        lastPostedFrameProgressMs = 0;
        lastStatsLogMs = 0;
        outputStalled = false;
        outputRecoveryProgressSamples = 0;
    }

    private void scheduleDisplayMonitor() {
        if (wfgActive && !displayMonitorScheduled && ViewCompat.isAttachedToWindow(this)) {
            displayMonitorScheduled = true;
            postDelayed(displayMonitor, DISPLAY_MONITOR_INTERVAL_MS);
        }
    }

    private void monitorDisplay() {
        if (!wfgActive) return;
        final boolean failed;
        final long posted;
        try {
            failed = WfgNativeBridge.isFailed();
            posted = WfgNativeBridge.getPostedFrameCount();
        } catch (Throwable error) {
            handleNativeFailure();
            return;
        }
        if (failed) {
            handleNativeFailure();
            return;
        }
        long now = System.currentTimeMillis();
        if (posted > lastObservedPostedFrameCount) {
            lastObservedPostedFrameCount = posted;
            lastPostedFrameProgressMs = now;
            boolean firstVisibleFrame = !wfgDisplayActive && !outputStalled;
            if (outputStalled) {
                // Do not alternate two Surface-backed renderers on every brief GPU recovery.
                // Require sustained output progress before returning to WFG display.
                outputRecoveryProgressSamples++;
                if (outputRecoveryProgressSamples >= DISPLAY_RECOVERY_PROGRESS_SAMPLES) {
                    outputStalled = false;
                    outputRecoveryProgressSamples = 0;
                    setWfgDisplayActive(true);
                    FrameGenLog.milestone(TAG, "WFG output recovered posted=" + posted);
                }
            } else {
                setWfgDisplayActive(true);
            }
            WfgStatsModule.reportState("active", "");
            if (firstVisibleFrame) {
                FrameGenLog.milestone(TAG, "WFG output visible captured="
                        + readCapturedFrameCount() + " generated="
                        + readGeneratedFrameCount() + " posted=" + posted);
            }
        } else if (outputStalled) {
            outputRecoveryProgressSamples = 0;
        } else if (wfgDisplayActive
                && now - lastPostedFrameProgressMs > DISPLAY_STALL_FALLBACK_MS) {
            outputStalled = true;
            outputRecoveryProgressSamples = 0;
            setWfgDisplayActive(false);
            // A display stall is a recoverable overload state, not a native failure. Keep the
            // counters and context alive while the ordinary renderer provides visible frames.
            WfgStatsModule.reportState("active", "");
            FrameGenLog.w(TAG, "WFG output stalled captured=" + readCapturedFrameCount()
                    + " generated=" + readGeneratedFrameCount() + " posted=" + posted);
        }
        if (now - lastStatsLogMs >= 5000L) {
            lastStatsLogMs = now;
            FrameGenLog.i(TAG, "WFG counters captured=" + readCapturedFrameCount()
                    + " generated=" + readGeneratedFrameCount() + " posted=" + posted);
        }
        scheduleDisplayMonitor();
    }

    private void handleNativeFailure() {
        if (!wfgActive && !bootstrapInProgress) return;
        wfgUnavailable = true;
        restoreWindowRefreshRate();
        String failureReason = readNativeFailureReason("native");
        WfgStatsModule.reportState("failed", failureReason);
        teardownWfg("native_failed");
        FrameGenLog.w(TAG, "WFG native path failed reason=" + failureReason
                + "; using WebRTC renderer");
    }

    private void teardownWfg(String reason) {
        stopDisplayMonitor();
        session++;
        boolean destroyNative = nativeContextOwned || bootstrapInProgress;
        nativeContextOwned = false;
        WfgStatsModule.reportNativeContextReady(false);
        bootstrapInProgress = false;
        wfgActive = false;
        releaseInputReader();
        setWfgDisplayActive(false);
        if ("bypass".equals(reason) || "view_detached".equals(reason)
                || "stream_changed".equals(reason)) {
            WfgStatsModule.reportState("bypass", reason);
        }
        FrameGenLog.milestone(TAG, "WFG teardown reason=" + reason);
        if (!destroyNative) return;
        WFG_WORKER.execute(() -> {
            try { WfgNativeBridge.setOutputSurface(null, 0, 0); }
            catch (Throwable error) { Log.w(TAG, "Failed to clear WFG surface", error); }
            try { WfgRuntime.destroyContext(); }
            catch (Throwable error) { Log.w(TAG, "Failed to destroy WFG context", error); }
        });
    }

    private float currentRefreshRate() {
        Display display = outputView.getDisplay();
        float refreshRate = display == null ? 0f : display.getRefreshRate();
        return refreshRate > 1f ? refreshRate : 60f;
    }

    private float targetRefreshRate() {
        return requestedWindowRate > 1f ? requestedWindowRate : currentRefreshRate();
    }

    @Override
    protected void onWindowVisibilityChanged(int visibility) {
        super.onWindowVisibilityChanged(visibility);
        if (visibility == VISIBLE && !bypass) updateWindowRefreshRate();
        else if (visibility != VISIBLE) restoreWindowRefreshRate();
    }

    private Display.Mode preferredMode() {
        Display display = getDisplay();
        if (display == null) return null;
        Display.Mode current = display.getMode();
        Display.Mode[] modes = display.getSupportedModes();
        float[] rates = new float[modes.length];
        for (int i = 0; i < modes.length; i++) {
            Display.Mode mode = modes[i];
            if (mode.getPhysicalWidth() == current.getPhysicalWidth()
                    && mode.getPhysicalHeight() == current.getPhysicalHeight()) {
                rates[i] = mode.getRefreshRate();
            }
        }
        float target = FrameMultiplier.preferredRate(rates);
        for (int i = 0; i < modes.length; i++) {
            if (rates[i] == target && target > 0f) return modes[i];
        }
        return current;
    }

    private void updateWindowRefreshRate() {
        if (!isAttachedToWindow() || getWindowVisibility() != VISIBLE || bypass || wfgUnavailable) {
            return;
        }
        Context context = getContext();
        Activity activity = context instanceof ReactContext
                ? ((ReactContext) context).getCurrentActivity()
                : context instanceof Activity ? (Activity) context : null;
        if (activity == null || activity.isDestroyed()) return;

        Window window = activity.getWindow();
        WindowManager.LayoutParams attrs = window.getAttributes();
        if (refreshWindow == null) {
            if (attrs.preferredDisplayModeId != 0) return;
            previousWindowRate = attrs.preferredRefreshRate;
        } else if (window != refreshWindow
                || attrs.preferredDisplayModeId != requestedModeId
                || attrs.preferredRefreshRate != requestedWindowRate) {
            return;
        }
        Display.Mode mode = preferredMode();
        if (mode == null || mode.getRefreshRate() <= 60.5f) return;
        if (refreshWindow != null && requestedModeId == mode.getModeId()) return;
        requestedModeId = mode.getModeId();
        requestedWindowRate = mode.getRefreshRate();
        refreshWindow = window;
        attrs.preferredRefreshRate = requestedWindowRate;
        attrs.preferredDisplayModeId = requestedModeId;
        window.setAttributes(attrs);
        if (wfgActive) {
            requestOutputRefreshRate(outputView.getHolder().getSurface(), requestedWindowRate);
        }
    }

    private void restoreWindowRefreshRate() {
        Window window = refreshWindow;
        if (window == null) return;
        refreshWindow = null;
        WindowManager.LayoutParams attrs = window.getAttributes();
        boolean ownedRate = attrs.preferredRefreshRate == requestedWindowRate;
        boolean ownedMode = attrs.preferredDisplayModeId == requestedModeId;
        if (ownedRate) attrs.preferredRefreshRate = previousWindowRate;
        if (ownedMode) attrs.preferredDisplayModeId = 0;
        if (ownedMode || ownedRate) window.setAttributes(attrs);
        requestedWindowRate = 0f;
        requestedModeId = 0;
    }

    private void requestOutputRefreshRate(Surface surface, float refreshRate) {
        if (surface == null || !surface.isValid()
                || refreshRate <= 0f || Build.VERSION.SDK_INT < Build.VERSION_CODES.R) return;
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                surface.setFrameRate(
                        refreshRate,
                        Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE,
                        Surface.CHANGE_FRAME_RATE_ALWAYS
                );
            } else {
                surface.setFrameRate(refreshRate, Surface.FRAME_RATE_COMPATIBILITY_FIXED_SOURCE);
            }
        } catch (IllegalArgumentException | IllegalStateException error) {
            Log.w(TAG, "setFrameRate(" + refreshRate + "Hz) failed", error);
        }
    }

    private long readCapturedFrameCount() {
        try { return WfgNativeBridge.getCapturedFrameCount(); }
        catch (Throwable error) { return 0; }
    }

    private long readGeneratedFrameCount() {
        try { return WfgNativeBridge.getGeneratedFrameCount(); }
        catch (Throwable error) { return 0; }
    }

    private long readPostedFrameCount() {
        try { return WfgNativeBridge.getPostedFrameCount(); }
        catch (Throwable error) { return 0; }
    }

    private String readNativeFailureReason(String fallback) {
        try {
            String reason = WfgNativeBridge.getFailureReason();
            return reason == null || reason.isEmpty() ? fallback : reason;
        } catch (Throwable error) {
            return fallback;
        }
    }

    private void setWfgDisplayActive(boolean active) {
        if (wfgDisplayActive == active) return;
        wfgDisplayActive = active;
        requestRendererLayout();
    }

    private void applyRendererLayoutAspectRatio(int layoutWidth, int layoutHeight) {
        if (layoutWidth <= 0 || layoutHeight <= 0 || !ensureEglLayoutAspectReflectionReady()) {
            return;
        }
        try {
            Object eglRenderer = surfaceViewRendererEglRendererField.get(renderer);
            if (eglRenderer != null) {
                eglRendererSetLayoutAspectRatioMethod.invoke(
                        eglRenderer,
                        layoutWidth / (float) layoutHeight
                );
            }
        } catch (Throwable error) {
            if (!eglLayoutAspectReflectionFailed) {
                eglLayoutAspectReflectionFailed = true;
                Log.w(TAG, "Failed to preserve WFG renderer aspect ratio", error);
            }
        }
    }

    private boolean ensureEglLayoutAspectReflectionReady() {
        synchronized (EGL_LAYOUT_ASPECT_REFLECTION_LOCK) {
            if (eglLayoutAspectReflectionReady) return true;
            try {
                surfaceViewRendererEglRendererField =
                        SurfaceViewRenderer.class.getDeclaredField("eglRenderer");
                surfaceViewRendererEglRendererField.setAccessible(true);
                Class<?> eglRendererClass = Class.forName("org.webrtc.EglRenderer");
                eglRendererSetLayoutAspectRatioMethod =
                        eglRendererClass.getMethod("setLayoutAspectRatio", float.class);
                eglLayoutAspectReflectionReady = true;
                return true;
            } catch (Throwable error) {
                if (!eglLayoutAspectReflectionFailed) {
                    eglLayoutAspectReflectionFailed = true;
                    Log.w(TAG, "Unable to preserve WFG renderer aspect ratio", error);
                }
                return false;
            }
        }
    }

    @SuppressLint("WrongCall")
    private void requestRendererLayout() {
        renderer.requestLayout();
        outputView.requestLayout();
        requestLayout();
        if (!ViewCompat.isInLayout(this)) {
            onLayout(false, getLeft(), getTop(), getRight(), getBottom());
        }
    }

    private Object getFallbackDrawer() {
        if (fallbackDrawer != null) return fallbackDrawer;
        try {
            fallbackDrawer = Class.forName("org.webrtc.GlRectDrawer").getConstructor().newInstance();
        } catch (Throwable error) {
            Log.e(TAG, "Failed to create fallback drawer", error);
        }
        return fallbackDrawer;
    }

    private void invokeFallbackDrawer(String name, Object[] args) {
        Object drawer = getFallbackDrawer();
        if (drawer == null) return;
        try {
            Method method = findMethod(drawer.getClass(), name, args == null ? 0 : args.length);
            if (method != null) method.invoke(drawer, args == null ? new Object[0] : args);
        } catch (Throwable error) {
            Log.e(TAG, "Fallback drawer invocation failed: " + name, error);
        }
    }

    private Method findMethod(Class<?> type, String name, int argumentCount) {
        for (Method method : type.getMethods()) {
            if (method.getName().equals(name) && method.getParameterCount() == argumentCount) return method;
        }
        return null;
    }

    private synchronized void releaseDrawerResources() {
        try {
            exportProcessor.setExportSurface(null, 0, 0);
            exportProcessor.release();
        } catch (Throwable error) {
            Log.w(TAG, "Failed to release WFG export processor", error);
        }
        exportProcessorInitialized = false;
        drawerProxy = null;
        if (fallbackDrawer != null) {
            try {
                Method release = findMethod(fallbackDrawer.getClass(), "release", 0);
                if (release != null) release.invoke(fallbackDrawer);
            } catch (Throwable error) {
                Log.w(TAG, "Failed to release fallback drawer", error);
            }
            fallbackDrawer = null;
        }
    }

    private int parseInt(String value, int fallback) {
        try { return Integer.parseInt(value); }
        catch (NumberFormatException error) { return fallback; }
    }
}
