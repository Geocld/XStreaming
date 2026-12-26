package com.oney.WebRTCModule;

import android.annotation.SuppressLint;
import android.app.Activity;
import android.content.Context;
import android.graphics.Color;
import android.graphics.Point;
import android.graphics.SurfaceTexture;
import android.hardware.HardwareBuffer;
import android.hardware.display.DisplayManager;
import android.media.Image;
import android.media.ImageReader;
import android.opengl.GLES20;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.os.HandlerThread;
import android.util.Log;
import android.view.Display;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.view.WindowManager;

import androidx.core.view.ViewCompat;
import androidx.media3.common.util.GlUtil.GlException;
import androidx.media3.common.util.UnstableApi;

import com.facebook.react.bridge.ReactContext;
import com.facebook.react.modules.core.DeviceEventManagerModule;
import com.lsfg.android.session.NativeBridge;
import com.xstreaming.framegen.FrameCadence;
import com.xstreaming.framegen.FrameSampler;
import com.xstreaming.framegen.FrameTimeline;
import com.xstreaming.framegen.FrameMultiplier;
import com.xstreaming.framegen.FrameLoad;
import com.xstreaming.framegen.FrameOutputMonitor;
import com.xstreaming.framegen.FrameGenQuality;
import com.xstreaming.framegen.FrameGenStatsModule;
import com.xstreaming.framegen.FrameGenExportProcessor;
import com.xstreaming.framegen.FrameGenLog;
import com.xstreaming.framegen.LsfgRuntime;
import com.xstreaming.framegen.Lsfg31Backend;
import com.xstreaming.fsr.FsrVideoProcessor;
import com.xstreaming.gl.VideoProcessingGLSurfaceView;

import org.webrtc.EglBase;
import org.webrtc.MediaStream;
import org.webrtc.RendererCommon;
import org.webrtc.RendererCommon.RendererEvents;
import org.webrtc.RendererCommon.ScalingType;
import org.webrtc.SurfaceViewRenderer;
import org.webrtc.VideoFrame;
import org.webrtc.VideoSink;
import org.webrtc.VideoTrack;
import com.xstreaming.framegen.FrameClock;
import com.xstreaming.framegen.DecodedTime;

import java.lang.reflect.Field;
import java.lang.reflect.InvocationHandler;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;
import java.lang.reflect.Proxy;
import java.util.ArrayDeque;
import java.util.List;
import java.util.Objects;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.atomic.AtomicInteger;

@UnstableApi
public class RTCFrameGenVideoView extends ViewGroup {
    private static final ScalingType DEFAULT_SCALING_TYPE = ScalingType.SCALE_ASPECT_FIT;
    private static final String TAG = "RTCFrameGenVideoView";
    private static final int VIDEO_FORMAT_MODE_AUTO = 0;
    private static final int VIDEO_FORMAT_MODE_STRETCH = 1;
    private static final int VIDEO_FORMAT_MODE_ZOOM = 2;
    private static final int VIDEO_FORMAT_MODE_FIXED_RATIO = 3;
    private static final int EXPORT_BACKLOG_KEEP_FRAMES = 2;
    // Native queue + one in-flight copy + Java backlog + one acquire before trimming.
    private static final int EXPORT_QUEUE_DEPTH =
            LsfgRuntime.STREAM_QUEUE_DEPTH + 1 + EXPORT_BACKLOG_KEEP_FRAMES + 1;
    private static final int DEBUG_FRAME_LOG_LIMIT = 12;
    private static final long DISPLAY_MONITOR_INTERVAL_MS = 500L;
    private static final int DRAW_LOG_LIMIT = 12;

    private static final Object EGL_LAYOUT_ASPECT_REFLECTION_LOCK = new Object();
    private static Field surfaceViewRendererEglRendererField;
    private static Method eglRendererSetLayoutAspectRatioMethod;
    private static boolean eglLayoutAspectReflectionReady;

    private final Object layoutSyncRoot = new Object();
    private final SurfaceViewRenderer inputRenderer;
    private final FsrVideoProcessor outputVideoProcessor;
    private final VideoProcessingGLSurfaceView outputDisplayView;
    private final FrameGenExportProcessor exportProcessor;

    private int frameHeight;
    private int frameRotation;
    private int frameWidth;
    private boolean mirror;
    private boolean rendererAttached;
    private ScalingType scalingType;
    private int videoFormatMode = VIDEO_FORMAT_MODE_AUTO;
    private float videoFormatAspectRatio;
    private String videoFormat = "";
    private boolean eglLayoutAspectReflectionFailed;
    private String streamURL;
    private VideoTrack videoTrack;

    private boolean fsrEnabled;
    private float fsrSharpness = 2f;
    private boolean logVerbose;
    private volatile boolean bypass;
    private volatile int requestedFps = 60;
    private int activeMode = 60;
    private int lastAutoFps = -1;
    private long probeStartNs;
    private volatile int videoFps = 60;
    // Only touched by the GL drawer, before exporting to the ImageReader.
    private final FrameClock frameClock = new FrameClock();
    private final TimedTexture.Stamp stamp = new TimedTexture.Stamp();
    private final VideoSink timedSink = this::renderFrame;
    private int sourceSamples;
    private int clockSamples;
    private final FrameSampler sampler = new FrameSampler();
    private boolean sampleAt30;

    // NativeBridge owns a single process-wide Vulkan context. Queue shutdown
    // behind any unfinished initialization, even when React replaces the view.
    private static final ExecutorService LSFG_WORKER = Executors.newSingleThreadExecutor();
    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private int session;
    private FrameGenQuality requestedQuality = FrameGenQuality.BALANCED;
    private FrameGenQuality activeQuality;
    private int requestedPyramid, activePyramid;
    private boolean requestedMixed, activeMixed;
    private boolean requestedLegacy, activeLegacy;
    private int requestedGuard, activeGuard;
    private final FrameLoad frameLoad = new FrameLoad();
    private final long[] loadWindow = new long[6];
    private long lastWindow;
    private int requestedMultiplier = FrameMultiplier.DEFAULT_MULTIPLIER;
    private int allocatedMultiplier;
    private int currentMultiplier;
    private int pendingMultiplier;
    private float activeRefreshRate;
    private float stableRefreshRate;
    private Window refreshWindow;
    private int requestedContentRate;
    private float previousWindowRate;
    private float requestedWindowRate;
    private int requestedModeId;
    private volatile boolean framegenActive;
    private volatile boolean framegenDisplayActive;
    private boolean framegenUnavailable;
    private volatile boolean bootstrapInProgress;
    private boolean exportProcessorInitialized;
    private boolean pendingDisplayModeLayout;
    private boolean displayMonitorScheduled;
    private final FrameOutputMonitor outputMonitor = new FrameOutputMonitor();
    private Object framegenDrawerProxy;
    private Object fallbackDrawer;

    private ImageReader inputReader;
    private Runnable releaseReaderOwner;
    private volatile FrameTimeline exportTimeline;
    private HandlerThread inputThread;
    private Handler inputHandler;
    private volatile int exportedFrameLogCount;
    private int drawLogCount;
    private Surface pendingExportSurface;
    private int pendingExportWidth;
    private int pendingExportHeight;

    private SurfaceTexture outputSurfaceTexture;
    private Surface outputSurface;
    private int outputSurfaceWidth;
    private int outputSurfaceHeight;
    private Surface lastBoundOutputSurface;
    private int lastBoundOutputWidth;
    private int lastBoundOutputHeight;
    private volatile boolean outputSurfaceReady;

    private final RendererEvents rendererEvents = new RendererEvents() {
        @Override
        public void onFirstFrameRendered() {
            RTCFrameGenVideoView.this.onFirstFrameRendered();
        }

        @Override
        public void onFrameResolutionChanged(int videoWidth, int videoHeight, int rotation) {
            RTCFrameGenVideoView.this.onFrameResolutionChanged(videoWidth, videoHeight, rotation);
        }
    };

    private final Runnable requestLayoutRunnable = this::requestRendererLayout;
    private final Runnable framegenDisplayMonitorRunnable = () -> {
        displayMonitorScheduled = false;
        monitorFramegenDisplay();
    };

    public RTCFrameGenVideoView(Context context) {
        super(context);

        FrameGenLog.init(context);
        exportProcessor = new FrameGenExportProcessor(context.getApplicationContext());

        inputRenderer = new SurfaceViewRenderer(context);
        inputRenderer.setBackgroundColor(Color.BLACK);
        addView(inputRenderer);

        outputVideoProcessor = new FsrVideoProcessor(context.getApplicationContext());
        outputVideoProcessor.setFsrEnabled(false);
        outputDisplayView = new VideoProcessingGLSurfaceView(
                context,
                false,
                true,
                outputVideoProcessor,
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
        // SurfaceView can replace its visible buffer queue independently of
        // the offscreen texture (including a 1x1 -> fullscreen transition).
        outputDisplayView.getHolder().addCallback(new SurfaceHolder.Callback() {
            @Override public void surfaceCreated(SurfaceHolder holder) {}
            @Override public void surfaceDestroyed(SurfaceHolder holder) {}
            @Override public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
                if (refreshWindow != null && width > 1 && height > 1) {
                    requestOutputRefreshRate(holder.getSurface(), requestedWindowRate);
                }
            }
        });
        addView(outputDisplayView);

        setMirror(false);
        setScalingType(DEFAULT_SCALING_TYPE);
    }

    @Override
    protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        DisplayManager displays = getContext().getSystemService(DisplayManager.class);
        if (displays != null) displays.registerDisplayListener(refreshListener, getHandler());
        framegenUnavailable = false;
        FrameGenStatsModule.reportOutput(null);
        updateWindowRefreshRate();
        com.xstreaming.recording.GameRecorder.getInstance().setFrameGenActive(true);
        outputDisplayView.onResume();
        tryAddRendererToVideoTrack();
    }

    @Override
    protected void onDetachedFromWindow() {
        try {
            DisplayManager displays = getContext().getSystemService(DisplayManager.class);
            if (displays != null) displays.unregisterDisplayListener(refreshListener);
            restoreWindowRefreshRate();
            com.xstreaming.recording.GameRecorder.getInstance().setFrameGenActive(false);
            removeRendererFromVideoTrack();
            teardownLsfg();
            releaseInputReader();
            stopFramegenDisplayMonitor();
            outputDisplayView.onPause();
        } finally {
            super.onDetachedFromWindow();
        }
    }

    private void onFirstFrameRendered() {
        post(() -> {
            Log.d(TAG, "First frame rendered (framegen view).");
            inputRenderer.setBackgroundColor(Color.TRANSPARENT);
        });
    }

    private void onFrameResolutionChanged(int videoWidth, int videoHeight, int rotation) {
        boolean changed = false;
        synchronized (layoutSyncRoot) {
            if (this.frameHeight != videoHeight) {
                this.frameHeight = videoHeight;
                changed = true;
            }
            if (this.frameRotation != rotation) {
                this.frameRotation = rotation;
                changed = true;
            }
            if (this.frameWidth != videoWidth) {
                this.frameWidth = videoWidth;
                changed = true;
            }
        }
        if (videoWidth > 0 && videoHeight > 0) {
            outputDisplayView.setFrameInputSize(videoWidth, videoHeight);
            applyOutputSurfaceBufferSize(videoWidth, videoHeight);
            // Remote Play may deliver a few frames at the console's default
            // resolution before applying the requested stream size.
            mainHandler.post(() -> {
                if (!ViewCompat.isAttachedToWindow(this)) return;
                synchronized (layoutSyncRoot) {
                    if (frameWidth != videoWidth || frameHeight != videoHeight) return;
                }
                if (framegenActive && inputReader != null
                        && (inputReader.getWidth() != videoWidth || inputReader.getHeight() != videoHeight)) {
                    teardownLsfg();
                }
                if (framegenActive) bindNativeOutputSurface();
                maybeStartFramegen(videoWidth, videoHeight);
            });
        }
        if (changed) {
            post(requestLayoutRunnable);
        }
    }

    @Override
    protected void onLayout(boolean changed, int l, int t, int r, int b) {
        int height = b - t;
        int width = r - l;
        int childLeft = 0;
        int childTop = 0;
        int childRight = 0;
        int childBottom = 0;

        if (height > 0 && width > 0) {
            int frameHeight;
            int frameRotation;
            int frameWidth;
            ScalingType scalingType;
            int videoFormatMode;
            float videoFormatAspectRatio;

            synchronized (layoutSyncRoot) {
                frameHeight = this.frameHeight;
                frameRotation = this.frameRotation;
                frameWidth = this.frameWidth;
                scalingType = this.scalingType;
                videoFormatMode = this.videoFormatMode;
                videoFormatAspectRatio = this.videoFormatAspectRatio;
            }

            if (videoFormatMode == VIDEO_FORMAT_MODE_STRETCH) {
                childRight = width;
                childBottom = height;
            } else if (frameHeight > 0 && frameWidth > 0) {
                float frameAspectRatio = (frameRotation % 180 == 0)
                        ? frameWidth / (float) frameHeight
                        : frameHeight / (float) frameWidth;
                float targetAspectRatio = videoFormatMode == VIDEO_FORMAT_MODE_FIXED_RATIO
                        ? videoFormatAspectRatio
                        : frameAspectRatio;
                ScalingType layoutScalingType = videoFormatMode == VIDEO_FORMAT_MODE_ZOOM
                        ? ScalingType.SCALE_ASPECT_FILL
                        : scalingType;
                Point frameDisplaySize = RendererCommon.getDisplaySize(
                        layoutScalingType,
                        targetAspectRatio,
                        width,
                        height
                );
                childLeft = (width - frameDisplaySize.x) / 2;
                childTop = (height - frameDisplaySize.y) / 2;
                childRight = childLeft + frameDisplaySize.x;
                childBottom = childTop + frameDisplaySize.y;
            }
        }

        if (framegenDisplayActive) {
            outputDisplayView.setAlpha(1f);
            inputRenderer.layout(-1, -1, 0, 0);
            outputDisplayView.layout(childLeft, childTop, childRight, childBottom);
        } else {
            outputDisplayView.setAlpha(0f);
            inputRenderer.layout(childLeft, childTop, childRight, childBottom);
            outputDisplayView.layout(0, 0, 1, 1);
        }
        applyRendererLayoutAspectRatio(childRight - childLeft, childBottom - childTop);
        pendingDisplayModeLayout = false;
    }

    public void setMirror(boolean mirror) {
        if (this.mirror != mirror) {
            this.mirror = mirror;
            inputRenderer.setMirror(mirror);
            requestRendererLayout();
        }
    }

    public void setObjectFit(String objectFit) {
        ScalingType next = "cover".equals(objectFit)
                ? ScalingType.SCALE_ASPECT_FILL
                : ScalingType.SCALE_ASPECT_FIT;
        setScalingType(next);
    }

    public void setVideoFormat(String videoFormat) {
        String normalized = videoFormat == null ? "" : videoFormat.trim();
        if (Objects.equals(this.videoFormat, normalized)) {
            return;
        }

        this.videoFormat = normalized;
        synchronized (layoutSyncRoot) {
            if (normalized.isEmpty()) {
                videoFormatMode = VIDEO_FORMAT_MODE_AUTO;
                videoFormatAspectRatio = 0f;
            } else if ("Stretch".equals(normalized)) {
                videoFormatMode = VIDEO_FORMAT_MODE_STRETCH;
                videoFormatAspectRatio = 0f;
            } else if ("Zoom".equals(normalized)) {
                videoFormatMode = VIDEO_FORMAT_MODE_ZOOM;
                videoFormatAspectRatio = 0f;
            } else {
                float parsedRatio = parseVideoAspectRatio(normalized);
                if (parsedRatio > 0f) {
                    videoFormatMode = VIDEO_FORMAT_MODE_FIXED_RATIO;
                    videoFormatAspectRatio = parsedRatio;
                } else {
                    videoFormatMode = VIDEO_FORMAT_MODE_AUTO;
                    videoFormatAspectRatio = 0f;
                }
            }
        }
        requestRendererLayout();
    }

    void setStreamURL(String streamURL) {
        if (!Objects.equals(streamURL, this.streamURL)) {
            VideoTrack candidateTrack = getVideoTrackForStreamURL(streamURL);
            if (this.videoTrack != candidateTrack) {
                setVideoTrack(null);
            }
            this.streamURL = streamURL;
            setVideoTrack(candidateTrack);
        }
    }

    public void setZOrder(int zOrder) {
        switch (zOrder) {
            case 0:
                inputRenderer.setZOrderMediaOverlay(false);
                break;
            case 1:
                inputRenderer.setZOrderMediaOverlay(true);
                break;
            case 2:
                inputRenderer.setZOrderOnTop(true);
                break;
            default:
                break;
        }
    }

    public void setFsrEnabled(boolean enabled) {
        fsrEnabled = enabled;
        outputVideoProcessor.setFsrEnabled(enabled);
    }

    public void setFsrSharpness(float sharpness) {
        fsrSharpness = sharpness;
        outputVideoProcessor.setSharpness(sharpness / 10f);
    }

    public void setEnhancementMode(String mode) {
        outputVideoProcessor.setEnhancementMode(mode);
    }

    public void setLogVerbose(boolean enabled) {
        logVerbose = enabled;
        FrameGenLog.configure(getContext(), enabled);
    }


    public void setFramegenLegacy(boolean legacy) {
        if (legacy == requestedLegacy) return;
        requestedLegacy = legacy;
        restartPreset();
    }

    public void setFramegenGuard(int guard) {
        if (guard != 1 && guard != 2) guard = 0;
        if (guard == requestedGuard) return;
        requestedGuard = guard;
        restartPreset();
    }

    public void setFramegenMixed(boolean mixed) {
        if (requestedMixed == mixed) return;
        requestedMixed = mixed;
        restartPreset();
    }

    public void setFramegenPyramid(int mode) {
        if (mode < 0 || mode > 2) mode = 0;
        if (requestedPyramid == mode) return;
        requestedPyramid = mode;
        restartPreset();
    }

    public void setFramegenQuality(int value) {
        FrameGenQuality quality = FrameGenQuality.fromSetting(value);
        if (requestedQuality == quality) return;
        requestedQuality = quality;
        restartPreset();
    }

    private void restartPreset() {
        frameLoad.reset();
        // Allow recovery if this GPU could not initialize the previous preset.
        if (framegenUnavailable && activeQuality != null) {
            framegenUnavailable = false;
            FrameGenStatsModule.reportOutput(null);
            updateWindowRefreshRate();
        }
    }

    public void setFramegenMultiplier(int multiplier) {
        if (requestedMultiplier == multiplier) return;
        frameLoad.reset();
        requestedMultiplier = multiplier;
        // Auto and manual can have the same factor and the same window mode.
        // Switch the native pacing policy even if neither value changed.
        if (framegenActive) updatePacing();
    }

    private int selectedMultiplier() {
        int fps = requestedFps == 0 ? videoFps : requestedFps;
        int selected = frameLoad.select(requestedMultiplier, fps, stableRefreshRate);
        FrameGenStatsModule.reportLimit(frameLoad.reason());
        return selected;
    }

    private void applyMultiplier(int multiplier) {
        NativeBridge.setOutputMultiplier(multiplier);
        currentMultiplier = multiplier;
        FrameGenStatsModule.reportMultiplier(multiplier);
        FrameGenLog.milestone(TAG, "FG multiplier=" + multiplier + " refresh=" + activeRefreshRate
                + " requested=" + requestedMultiplier + " input=" + videoFps);
    }

    public void setBypass(boolean bypass) {
        if (this.bypass != bypass) {
            this.bypass = bypass;
            if (framegenActive) {
                try {
                    NativeBridge.setBypass(bypass);
                } catch (Throwable t) {
                    FrameGenLog.w(TAG, "setBypass failed", t);
                }
            }
        }
    }

    public void setVideoFps(int fps) {
        requestedFps = fps == 0 || fps == 30 ? fps : 60;
    }

    private boolean updateInputCadence(int texture, float[] matrix, long timeNs, int width, int height) {
        int mode = requestedFps;
        if (mode != activeMode) {
            exportProcessor.resetCadence();
            activeMode = mode;
            probeStartNs = timeNs;
            lastAutoFps = -1;
        }
        FrameCadence cadence = mode == 0
                ? exportProcessor.observeCadence(texture, matrix, timeNs, width, height) : null;
        int detected = cadence == null ? 0 : cadence.fps();
        if (cadence != null && detected != lastAutoFps) {
            lastAutoFps = detected;
            Log.i(TAG, "FG auto FPS=" + detected + " elapsedMs=" + (timeNs - probeStartNs) / 1_000_000);
        }
        FrameGenStatsModule.reportAutoFps(cadence != null ? detected : -1);
        int fps = mode == 30 || detected == 30 ? 30 : 60;
        boolean drop = mode == 30 || (cadence != null && cadence.dropAlternate());
        sampleAt30 = drop;
        if (fps != videoFps) {
            videoFps = fps;
        }
        // Let WebRTC draw while the probe warms up, without asking LSFG for
        // 120 FPS on an unknown stream. Never hide an active native surface.
        // Bound the wait for ambiguous content; manual modes and failed probes
        // must always keep exporting.
        return cadence == null || detected != 0 || framegenDisplayActive
                || timeNs - probeStartNs >= 750_000_000L;
    }

    private VideoTrack getVideoTrackForStreamURL(String streamURL) {
        VideoTrack result = null;
        if (streamURL != null) {
            ReactContext reactContext = (ReactContext) getContext();
            WebRTCModule module = reactContext.getNativeModule(WebRTCModule.class);
            MediaStream stream = module.getStreamForReactTag(streamURL);
            if (stream != null && !stream.videoTracks.isEmpty()) {
                result = stream.videoTracks.get(0);
            }
            if (result == null) {
                Log.w(TAG, "No video stream for react tag: " + streamURL);
            }
        }
        return result;
    }

    private void setVideoTrack(VideoTrack videoTrack) {
        VideoTrack oldVideoTrack = this.videoTrack;
        if (oldVideoTrack != videoTrack) {
            if (oldVideoTrack != null) {
                if (videoTrack == null) {
                    cleanInputRenderer();
                }
                removeRendererFromVideoTrack();
            }
            this.videoTrack = videoTrack;
            if (videoTrack != null) {
                tryAddRendererToVideoTrack();
                if (oldVideoTrack == null) {
                    cleanInputRenderer();
                }
            }
        }
    }

    private void cleanInputRenderer() {
        inputRenderer.setBackgroundColor(Color.BLACK);
        inputRenderer.clearImage();
    }

    private void renderFrame(VideoFrame frame) {
        VideoFrame.Buffer buffer = frame.getBuffer();
        if (buffer instanceof VideoFrame.TextureBuffer
                && ((VideoFrame.TextureBuffer) buffer).getType() == VideoFrame.TextureBuffer.Type.OES) {
            TimedTexture texture = new TimedTexture((VideoFrame.TextureBuffer) buffer,
                    DecodedTime.resolve(buffer, frame.getTimestampNs()), stamp);
            inputRenderer.onFrame(new VideoFrame(texture, frame.getRotation(), frame.getTimestampNs()));
        } else {
            inputRenderer.onFrame(frame);
        }
    }

    private void tryAddRendererToVideoTrack() {
        if (!rendererAttached && videoTrack != null && ViewCompat.isAttachedToWindow(this)) {
            EglBase.Context sharedContext = EglUtils.getRootEglBaseContext();
            if (sharedContext == null) {
                Log.e(TAG, "Failed to render a VideoTrack in framegen view!");
                reportRendererFailure("LSFG EGL context");
                return;
            }

            final boolean hasDrawer;
            try {
                hasDrawer = FrameGenRenderer.initialize(inputRenderer, sharedContext, rendererEvents,
                        () -> initRendererWithFrameGenDrawer(sharedContext, rendererEvents),
                        this::releaseDrawerResources);
            } catch (RuntimeException | LinkageError e) {
                FrameGenLog.w(TAG, "FG renderer initialization failed", e);
                reportRendererFailure("LSFG WebRTC EGL · " + e.getClass().getSimpleName());
                return;
            }
            DecodedTime.attach();
            VideoTrack track = videoTrack;
            ThreadUtils.runOnExecutor(() -> {
                try {
                    track.addSink(timedSink);
                } catch (Throwable tr) {
                    Log.e(TAG, "Failed to add renderer", tr);
                }
            });
            rendererAttached = true;
            if (!hasDrawer) {
                reportRendererFailure("LSFG EGL drawer");
                FrameGenLog.w(TAG, "FG drawer unavailable; using WebRTC renderer");
            } else {
                if (framegenUnavailable && activeQuality == null) {
                    framegenUnavailable = false;
                    FrameGenStatsModule.reportOutput(null);
                    updateWindowRefreshRate();
                }
                FrameGenLog.milestone(TAG, "FG drawer initialized with recordable EGL config");
            }
        }
    }

    private void reportRendererFailure(String reason) {
        if (framegenActive || bootstrapInProgress) {
            teardownLsfg();
            releaseInputReader();
        }
        // A preset change cannot repair a missing EGL drawer. Retry on reattachment.
        activeQuality = null;
        reportStartupFailure(reason);
    }

    private void removeRendererFromVideoTrack() {
        if (!rendererAttached) {
            return;
        }
        if (videoTrack != null) {
            VideoTrack track = videoTrack;
            ThreadUtils.runOnExecutor(() -> {
                try {
                    track.removeSink(timedSink);
                } catch (Throwable ignored) {
                    // Ignore track lifecycle race.
                }
            });
        }
        inputRenderer.release();
        releaseDrawerResources();
        DecodedTime.detach();
        rendererAttached = false;
        synchronized (layoutSyncRoot) {
            frameHeight = 0;
            frameRotation = 0;
            frameWidth = 0;
        }
        requestRendererLayout();
    }

    private boolean initRendererWithFrameGenDrawer(EglBase.Context sharedContext, RendererEvents events)
            throws ClassNotFoundException, InvocationTargetException, IllegalAccessException {
        Object drawer = getOrCreateFrameGenDrawerProxy();
        if (drawer == null) {
            return false;
        }
        Class<?> glDrawerClass = Class.forName("org.webrtc.RendererCommon$GlDrawer");
        Method[] methods = SurfaceViewRenderer.class.getMethods();
        for (Method method : methods) {
            if (!"init".equals(method.getName())) {
                continue;
            }
            Class<?>[] params = method.getParameterTypes();
            if (params.length == 4
                    && params[0] == EglBase.Context.class
                    && params[1] == RendererEvents.class
                    && params[2] == int[].class
                    && params[3].isAssignableFrom(glDrawerClass)) {
                method.invoke(inputRenderer, sharedContext, events, FrameGenRenderer.exportConfig(), drawer);
                return true;
            }
            if (params.length == 3
                    && params[0] == EglBase.Context.class
                    && params[1] == RendererEvents.class
                    && params[2].isAssignableFrom(glDrawerClass)) {
                method.invoke(inputRenderer, sharedContext, events, drawer);
                return true;
            }
        }
        return false;
    }

    private Object getOrCreateFrameGenDrawerProxy() {
        if (framegenDrawerProxy != null) {
            return framegenDrawerProxy;
        }
        try {
            Class<?> glDrawerClass = Class.forName("org.webrtc.RendererCommon$GlDrawer");
            framegenDrawerProxy = Proxy.newProxyInstance(
                    glDrawerClass.getClassLoader(),
                    new Class<?>[]{glDrawerClass},
                    new FrameGenDrawerInvocationHandler()
            );
            return framegenDrawerProxy;
        } catch (ClassNotFoundException e) {
            Log.e(TAG, "GlDrawer class not found", e);
            return null;
        }
    }

    private final class FrameGenDrawerInvocationHandler implements InvocationHandler {
        private final float[] identityMatrix = new float[]{
                1f, 0f, 0f, 0f,
                0f, 1f, 0f, 0f,
                0f, 0f, 1f, 0f,
                0f, 0f, 0f, 1f,
        };

        @Override
        public Object invoke(Object proxy, Method method, Object[] args) {
            String name = method.getName();
            if ("drawOes".equals(name)) {
                handleDrawOes(args);
                return null;
            }
            if ("drawRgb".equals(name) || "drawYuv".equals(name)) {
                invokeFallbackDrawer(name, args);
                return null;
            }
            if ("release".equals(name)) {
                releaseDrawerResources();
                invokeFallbackDrawer("release", null);
                return null;
            }
            if ("toString".equals(name)) {
                return "RTCFrameGenGlDrawer";
            }
            if ("hashCode".equals(name)) {
                return System.identityHashCode(proxy);
            }
            if ("equals".equals(name)) {
                return proxy == (args != null && args.length > 0 ? args[0] : null);
            }
            return null;
        }

        private void handleDrawOes(Object[] args) {
            if (args == null || args.length < 2) {
                return;
            }

            int textureId = getIntArg(args, 0, 0);
            float[] texMatrix = args[1] instanceof float[] ? (float[]) args[1] : identityMatrix;
            int frameWidth = getIntArg(args, 2, 0);
            int frameHeight = getIntArg(args, 3, 0);
            int viewportX = getIntArg(args, 4, 0);
            int viewportY = getIntArg(args, 5, 0);
            int viewportWidth = getIntArg(args, 6, frameWidth);
            int viewportHeight = getIntArg(args, 7, frameHeight);
            if (drawLogCount < DRAW_LOG_LIMIT) {
                FrameGenLog.milestone(TAG, "FG drawOes #" + (drawLogCount + 1)
                        + " tex=" + textureId
                        + " frame=" + frameWidth + "x" + frameHeight
                        + " viewport=" + viewportWidth + "x" + viewportHeight
                        + " active=" + framegenActive
                        + " display=" + framegenDisplayActive
                        + " pendingSurface=" + (pendingExportSurface != null)
                        + " unavailable=" + framegenUnavailable);
                drawLogCount++;
            }

            if (textureId == 0 || frameWidth <= 0 || frameHeight <= 0 || framegenUnavailable) {
                invokeFallbackDrawOes(args, viewportX, viewportY, viewportWidth, viewportHeight);
                return;
            }

            maybeStartFramegen(frameWidth, frameHeight);
            attachPendingExportSurfaceOnGlThread();

            boolean exported = false;
            try {
                ensureExportProcessorInitialized();
                long drawNs = System.nanoTime();
                long sourceNs = stamp.take();
                long timeNs = frameClock.sample(sourceNs, drawNs);
                if (clockSamples < 120) {
                    if (frameClock.usingSource()) sourceSamples++;
                    if (++clockSamples == 120) {
                        Log.i(TAG, "FG WebRTC timestamp deltas=" + sourceSamples + "/119");
                    }
                }
                // The WebRTC stream keeps running while Vulkan reallocates.
                // Keep sampling here so a rebuild cannot look like a stream gap.
                boolean ready = updateInputCadence(textureId, texMatrix, timeNs, frameWidth, frameHeight);
                FrameTimeline timeline = exportTimeline;
                if (ready && framegenActive && pendingExportSurface == null && timeline != null) {
                    // Probe every decoded frame, but don't export a second full-size
                    // texture for the same 30 FPS sample. Keep fallback drawing
                    // until the first native output has actually been posted.
                    if (sampler.accept(timeNs, sampleAt30 && !bypass)) {
                        long timestampUs = drawNs / 1000L;
                        timeline.submit(timestampUs, videoFps, timeNs);
                        exported = exportProcessor.draw(textureId, timestampUs, frameWidth, frameHeight, texMatrix);
                    } else {
                        exported = true;
                    }
                }
            } catch (Throwable t) {
                FrameGenLog.w(TAG, "Framegen export failed; fallback to default OES drawer", t);
            }

            if (!exported || !framegenDisplayActive) {
                invokeFallbackDrawOes(args, viewportX, viewportY, viewportWidth, viewportHeight);
            }
        }

        private void invokeFallbackDrawOes(
                Object[] args,
                int viewportX,
                int viewportY,
                int viewportWidth,
                int viewportHeight
        ) {
            if (viewportWidth > 0 && viewportHeight > 0) {
                GLES20.glViewport(viewportX, viewportY, viewportWidth, viewportHeight);
            }
            invokeFallbackDrawer("drawOes", args);
        }

        private int getIntArg(Object[] args, int index, int fallback) {
            if (index >= args.length || args[index] == null) {
                return fallback;
            }
            Object value = args[index];
            if (value instanceof Integer) {
                return (Integer) value;
            }
            if (value instanceof Number) {
                return ((Number) value).intValue();
            }
            return fallback;
        }
    }

    private synchronized void ensureExportProcessorInitialized() {
        if (exportProcessorInitialized) {
            return;
        }
        int major = 2;
        int minor = 0;
        String version = GLES20.glGetString(GLES20.GL_VERSION);
        if (version != null) {
            String cleaned = version.replace("OpenGL ES", "").trim();
            String[] parts = cleaned.split("[ .]");
            if (parts.length > 0) {
                major = parseInt(parts[0], 2);
            }
            if (parts.length > 1) {
                minor = parseInt(parts[1], 0);
            }
        }
        String extensions = GLES20.glGetString(GLES20.GL_EXTENSIONS);
        exportProcessor.initialize(major, minor, extensions == null ? "" : extensions);
        exportProcessor.setFsrEnabled(false);
        exportProcessorInitialized = true;
    }

    private void attachPendingExportSurfaceOnGlThread() {
        Surface surface = pendingExportSurface;
        if (surface == null) {
            return;
        }
        exportProcessor.setExportSurface(surface, pendingExportWidth, pendingExportHeight);
        FrameGenLog.milestone(TAG, "FG export surface attached on WebRTC GL thread "
                + pendingExportWidth + "x" + pendingExportHeight);
        pendingExportSurface = null;
    }

    private void reportStartupFailure(String reason) {
        framegenUnavailable = true;
        restoreWindowRefreshRate();
        setFramegenDisplayActive(false);
        reportOutputFailure(reason);
    }

    private void reportOutputFailure(String reason) {
        FrameGenStatsModule.reportOutput(reason);
        // Show a one-shot warning even if performance polling is turned off.
        ReactContext context = (ReactContext) getContext();
        if (context.hasActiveCatalystInstance()) {
            context.getJSModule(DeviceEventManagerModule.RCTDeviceEventEmitter.class)
                    .emit("XStreamingLsfgUnavailable", reason);
        }
    }

    private void maybeStartFramegen(int width, int height) {
        if (framegenActive || framegenUnavailable || bootstrapInProgress || !outputSurfaceReady) {
            return;
        }
        if (width <= 0 || height <= 0) {
            return;
        }
        if (Looper.myLooper() != Looper.getMainLooper()) {
            mainHandler.post(() -> maybeStartFramegen(width, height));
            return;
        }
        if (!rendererAttached || !ViewCompat.isAttachedToWindow(this)) return;
        FrameGenStatsModule.reportOutput(null);
        bootstrapInProgress = true;
        final int generation = ++session;
        activeRefreshRate = currentRefreshRate();
        stableRefreshRate = frameLoad.refresh(activeRefreshRate);
        final int multiplier = selectedMultiplier();
        final FrameGenQuality quality = requestedQuality;
        activeQuality = quality;
        final int pyramid = requestedPyramid;
        activePyramid = pyramid;
        final boolean mixed = requestedMixed;
        activeMixed = mixed;
        final boolean legacy = requestedLegacy;
        final int guard = requestedGuard;
        activeGuard = guard;
        activeLegacy = legacy;
        final String model = legacy ? "LSFG 3.1" : "LSFG 4.0";
        final int capacity = FrameMultiplier.capacity(requestedMultiplier, multiplier,
                Math.max(activeRefreshRate, requestedWindowRate));
        FrameGenLog.configure(getContext(), logVerbose);
        FrameGenLog.milestone(TAG, "FG bootstrap start " + width + "x" + height
                + " outputReady=" + outputSurfaceReady
                + " quality=" + quality);
        final Context appContext = getContext().getApplicationContext();
        final int renderWidth = width;
        final int renderHeight = height;
        LSFG_WORKER.execute(() -> {
            LsfgRuntime.PrepareResult prepareResult = LsfgRuntime.ensureReady(appContext, legacy);
            String failure = prepareResult.ready ? null : prepareResult.message;
            if (prepareResult.ready) {
                // The worker owns initialization. Read the diagnostic before a retry resets it.
                StringBuilder errors = new StringBuilder();
                Lsfg31Backend started = Lsfg31Backend.start(prepareResult.order, backend -> {
                    int rc = LsfgRuntime.initContext(appContext, renderWidth, renderHeight, capacity,
                            quality, pyramid, mixed, legacy, backend == Lsfg31Backend.CLASSIC, guard);
                    if (rc != 0) {
                        String detail = NativeBridge.getInitError();
                        if (errors.length() > 0) errors.append(" / ");
                        errors.append(model);
                        if (legacy) errors.append(" ").append(backend.name());
                        errors.append(" · ").append(detail.isEmpty() ? "initContext" : detail)
                                .append(" (rc=").append(rc).append(")");
                        FrameGenLog.w(TAG, errors.toString());
                    }
                    return rc;
                });
                if (started == null) {
                    failure = errors.length() > 0 ? errors.toString() : model + " · missing DLL";
                } else {
                    String name = NativeBridge.usesTiledPyramid() ? "Tiled" : "Original";
                    String precision = NativeBridge.usesMixedPrecision() ? "FP16 " : (mixed ? "FP16→FP32 " : "FP32 ");
                    LsfgRuntime.active31 = legacy ? started : null;
                    LsfgRuntime.activeKernel = started == Lsfg31Backend.CLASSIC
                            ? "LSFG 3.1 Classic FP32" + (guard == 0 ? "" : " + Guard")
                            : model + (legacy ? " Vulkan " : " ") + precision
                            + (pyramid == 0 ? "Auto→" : "") + name
                            + (guard == 0 ? "" : legacy && guard == 2 ? " + Lite" : " + Guard");
                }
            } else {
                FrameGenLog.w(TAG, "LSFG runtime unavailable: " + prepareResult.message);
            }

            final String startupFailure = failure;
            mainHandler.post(() -> {
                if (generation != session) return;
                bootstrapInProgress = false;
                // The decoder can resize while the Vulkan worker initializes.
                int latestWidth;
                int latestHeight;
                synchronized (layoutSyncRoot) {
                    latestWidth = frameWidth;
                    latestHeight = frameHeight;
                }
                if (legacy != requestedLegacy || guard != requestedGuard || mixed != requestedMixed || pyramid != requestedPyramid || quality != requestedQuality || (latestWidth > 0 && latestHeight > 0
                        && (latestWidth != renderWidth || latestHeight != renderHeight))) {
                    teardownLsfg();
                    maybeStartFramegen(latestWidth, latestHeight);
                    return;
                }
                if (startupFailure != null) {
                    reportStartupFailure(startupFailure);
                    FrameGenLog.milestone(TAG, "FG bootstrap failed before input reader");
                    return;
                }
                if (inputReader == null || inputReader.getWidth() != renderWidth
                        || inputReader.getHeight() != renderHeight) {
                    String reason = "LSFG ImageReader " + renderWidth + "x" + renderHeight;
                    try {
                        if (prepareInputReader(renderWidth, renderHeight)) reason = null;
                    } catch (RuntimeException | LinkageError e) {
                        reason += " · " + e.getClass().getSimpleName();
                        FrameGenLog.w(TAG, "FG input reader preparation failed", e);
                    }
                    if (reason != null) {
                        teardownLsfg();
                        releaseInputReader();
                        reportStartupFailure(reason);
                        return;
                    }
                }
                allocatedMultiplier = capacity;
                applyMultiplier(multiplier);
                framegenActive = true;
                try {
                    NativeBridge.setBypass(bypass);
                } catch (Throwable t) {
                    FrameGenLog.w(TAG, "initial setBypass failed", t);
                }
                bindNativeOutputSurface();
                setFramegenDisplayActive(false);
                startFramegenDisplayMonitor();
                FrameGenLog.milestone(TAG, "FG native path active " + renderWidth + "x" + renderHeight);
            });
        });
    }

    private void startFramegenDisplayMonitor() {
        stopFramegenDisplayMonitor();
        exportedFrameLogCount = 0;
        outputMonitor.reset(android.os.SystemClock.elapsedRealtime(), readPostedFrameCount());
        scheduleFramegenDisplayMonitor();
    }

    private void stopFramegenDisplayMonitor() {
        if (displayMonitorScheduled) {
            removeCallbacks(framegenDisplayMonitorRunnable);
            displayMonitorScheduled = false;
        }
    }

    private void scheduleFramegenDisplayMonitor() {
        if (!framegenActive || displayMonitorScheduled || !ViewCompat.isAttachedToWindow(this)) {
            return;
        }
        displayMonitorScheduled = true;
        postDelayed(framegenDisplayMonitorRunnable, DISPLAY_MONITOR_INTERVAL_MS);
    }

    // Keep display pacing current, but do not reconfigure the model from
    // transient display callbacks. Auto follows the filtered display rate.
    private final DisplayManager.DisplayListener refreshListener = new DisplayManager.DisplayListener() {
        @Override public void onDisplayAdded(int id) {}
        @Override public void onDisplayRemoved(int id) {}

        @Override public void onDisplayChanged(int id) {
            Display display = getDisplay();
            if (!framegenActive || display == null || display.getDisplayId() != id) return;
            updateTiming(currentRefreshRate());
        }
    };

    private void updatePacing() {
        NativeBridge.setVsyncPeriodNs(FrameMultiplier.pacingPeriodNs(requestedMultiplier, activeRefreshRate));
    }

    private void updateTiming(float hz) {
        if (hz != activeRefreshRate) {
            activeRefreshRate = hz;
            FrameGenLog.milestone(TAG, "FG display=" + hz + " target=" + requestedWindowRate + " factor=" + currentMultiplier);
            updatePacing();
        }
    }

    private void monitorFramegenDisplay() {
        if (!framegenActive) {
            return;
        }

        if (requestedContentRate != contentRate()) {
            updateWindowRefreshRate();
        }
        float hz = currentRefreshRate();
        updateTiming(hz);
        stableRefreshRate = frameLoad.refresh(hz);
        long tickMs = android.os.SystemClock.elapsedRealtime();
        // Discard the old path's last timing window before selecting a new multiplier.
        if (activeLegacy != requestedLegacy || activeGuard != requestedGuard || activeMixed != requestedMixed || activePyramid != requestedPyramid || activeQuality != requestedQuality) {
            frameLoad.reset();
            lastWindow = 0;
            restartFramegen();
            return;
        }
        frameLoad.tick(tickMs);
        if (!bypass && currentMultiplier > 1 && NativeBridge.getProfileWindowNs(loadWindow) == 6
                && loadWindow[5] > 0 && loadWindow[4] != lastWindow) {
            lastWindow = loadWindow[4];
            double workMs = lastWindow / (1e6 * loadWindow[5]);
            double queueMs = NativeBridge.getAverageQueueMs();
            frameLoad.observe(currentMultiplier, workMs, queueMs, tickMs);
            if (!activeLegacy && currentMultiplier == 2 && workMs > 0) {
                FrameGenStatsModule.recordV4Timing(frameLoad.overBudget(workMs, queueMs));
            }
        }
        int next = selectedMultiplier();
        // Raising the factor only needs a second tick if it would rebuild Vulkan.
        boolean reusable = FrameMultiplier.canReuse(allocatedMultiplier, next);
        if (next != currentMultiplier && (reusable || next < currentMultiplier || next == pendingMultiplier)) {
            // Pass-through works with any allocation. Retain the GPU context
            // while a 60 FPS menu temporarily replaces a 30 FPS game.
            if (!reusable) {
                restartFramegen();
                return;
            }
            applyMultiplier(next);
        }
        pendingMultiplier = next;

        long postedFrames = readPostedFrameCount();
        FrameOutputMonitor.State previous = outputMonitor.state();
        FrameOutputMonitor.State state = outputMonitor.update(tickMs, postedFrames,
                !bypass && outputSurfaceReady && isShown());
        if (state != previous) {
            if (state == FrameOutputMonitor.State.VISIBLE) {
                setFramegenDisplayActive(true);
                FrameGenStatsModule.reportOutput("");
                FrameGenLog.milestone(TAG, "FG output visible, posted=" + postedFrames);
            } else if (state == FrameOutputMonitor.State.NO_OUTPUT) {
                // Leave the monitor running so a late first frame can recover.
                reportOutputFailure(LsfgRuntime.activeKernel + (exportedFrameLogCount == 0
                        ? " · no input from ImageReader (5s)" : " · no first output (5s)"));
            } else if (state == FrameOutputMonitor.State.STALLED) {
                setFramegenDisplayActive(false);
                FrameGenStatsModule.reportOutput(LsfgRuntime.activeKernel + " · output stalled");
                FrameGenLog.w(TAG, "FG output stalled; fallback to WebRTC renderer posted=" + postedFrames);
            }
        }

        scheduleFramegenDisplayMonitor();
    }

    private long readPostedFrameCount() {
        try {
            return NativeBridge.getPostedFrameCount();
        } catch (Throwable t) {
            return 0;
        }
    }

    private boolean prepareInputReader(int width, int height) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) {
            return false;
        }

        releaseInputReader();
        inputThread = new HandlerThread("xstreaming-lsfg-input");
        inputThread.start();
        inputHandler = new Handler(inputThread.getLooper());

        inputReader = FrameGenImageReader.create(width, height, EXPORT_QUEUE_DEPTH);
        exportedFrameLogCount = 0;
        drawLogCount = 0;

        FrameTimeline timeline = new FrameTimeline(EXPORT_QUEUE_DEPTH * 2);
        // ImageReader.close() also closes every acquired Image. Keep one
        // owner on the input looper and one lease per frame held by native.
        ImageReader owner = inputReader;
        AtomicInteger references = new AtomicInteger(1);
        Runnable releaseReader = () -> {
            if (references.decrementAndGet() == 0) owner.close();
        };
        releaseReaderOwner = releaseReader;
        inputReader.setOnImageAvailableListener(reader -> {
            if (timeline != exportTimeline) return;
            ArrayDeque<Image> pendingImages = new ArrayDeque<>(EXPORT_BACKLOG_KEEP_FRAMES);
            try {
                int droppedStaleFrames = 0;
                // Startup can briefly retain a drained native queue while a new
                // one fills. Count all outstanding leases except the reader owner.
                while (references.get() - 1 + pendingImages.size() < EXPORT_QUEUE_DEPTH) {
                    Image nextImage = reader.acquireNextImage();
                    if (nextImage == null) {
                        break;
                    }
                    pendingImages.addLast(nextImage);
                    if (pendingImages.size() > EXPORT_BACKLOG_KEEP_FRAMES) {
                        try (Image stale = pendingImages.removeFirst()) {
                            timeline.acquire(stale.getTimestamp());
                        }
                        droppedStaleFrames++;
                    }
                }

                if (droppedStaleFrames > 0) {
                    FrameGenLog.i(TAG, "Trimmed export backlog dropped=" + droppedStaleFrames
                            + " kept=" + pendingImages.size());
                }

                while (!pendingImages.isEmpty()) {
                    Image image = pendingImages.removeFirst();
                    references.incrementAndGet();
                    Runnable release = () -> {
                        try {
                            image.close();
                        } finally {
                            releaseReader.run();
                        }
                    };
                    boolean transferred = false;
                    try (HardwareBuffer buffer = image.getHardwareBuffer()) {
                        long timestampNs = image.getTimestamp();
                        FrameTimeline.Sample sample = timeline.acquire(timestampNs);
                        if (sample == null || buffer == null || !framegenActive || timeline != exportTimeline) continue;
                        if (exportedFrameLogCount < DEBUG_FRAME_LOG_LIMIT) {
                            FrameGenLog.milestone(TAG, "FG ImageReader frame #" + (exportedFrameLogCount + 1)
                                    + " ts=" + timestampNs
                                    + " size=" + image.getWidth() + "x" + image.getHeight());
                        }
                        // AHardwareBuffer_acquire preserves the allocation, but only
                        // an open Image keeps this BufferQueue slot away from EGL.
                        transferred = NativeBridge.pushFrame(buffer, sample.timestampNs,
                                sample.intervalNs, sample.sequence, release);
                        if (transferred) exportedFrameLogCount++;
                    } finally {
                        if (!transferred) release.run();
                    }
                }
            } catch (Throwable t) {
                FrameGenLog.w(TAG, "pushFrame failed", t);
            } finally {
                while (!pendingImages.isEmpty()) {
                    pendingImages.removeFirst().close();
                }
            }
        }, inputHandler);

        Surface exportSurface = inputReader.getSurface();
        if (exportSurface == null) {
            releaseInputReader();
            return false;
        }
        pendingExportSurface = exportSurface;
        pendingExportWidth = width;
        pendingExportHeight = height;
        exportTimeline = timeline;
        FrameGenLog.milestone(TAG, "FG created ImageReader "
                + width + "x" + height
                + " usage=0x" + Long.toHexString(FrameGenImageReader.USAGE));
        return true;
    }

    private void releaseInputReader() {
        exportTimeline = null;
        pendingExportSurface = null;
        if (inputReader != null) {
            inputReader.setOnImageAvailableListener(null, null);
            // Run after any current listener. Never wait for Vulkan on the UI thread.
            if (!inputHandler.post(releaseReaderOwner)) releaseReaderOwner.run();
            releaseReaderOwner = null;
            inputReader = null;
        }
        if (inputThread != null) {
            inputThread.quitSafely();
            inputThread = null;
        }
        inputHandler = null;
    }

    private void attachOutputSurface(SurfaceTexture surfaceTexture) {
        if (surfaceTexture == null) {
            return;
        }
        int width = Math.max(1, frameWidth);
        int height = Math.max(1, frameHeight);
        surfaceTexture.setDefaultBufferSize(width, height);
        outputDisplayView.setFrameInputSize(width, height);

        if (outputSurface != null) {
            outputSurface.release();
        }
        outputSurfaceTexture = surfaceTexture;
        outputSurface = new Surface(surfaceTexture);
        outputSurfaceWidth = width;
        outputSurfaceHeight = height;
        outputSurfaceReady = outputSurface.isValid();
        if (outputSurfaceReady) {
            FrameGenLog.milestone(TAG, "FG output bridge surface ready -> " + width + "x" + height);
            if (framegenActive) {
                bindNativeOutputSurface();
            } else if (frameWidth > 0 && frameHeight > 0) {
                maybeStartFramegen(frameWidth, frameHeight);
            }
        }
    }

    private void detachOutputSurface() {
        outputSurfaceReady = false;
        outputSurfaceTexture = null;
        if (outputSurface != null) {
            outputSurface.release();
        }
        outputSurface = null;
        outputSurfaceWidth = 0;
        outputSurfaceHeight = 0;
        lastBoundOutputSurface = null;
        lastBoundOutputWidth = 0;
        lastBoundOutputHeight = 0;
        if (framegenActive) {
            try {
                NativeBridge.setOutputSurface(null, 0, 0);
            } catch (Throwable t) {
                Log.w(TAG, "Failed to clear LSFG output surface", t);
            }
        }
    }

    private void bindNativeOutputSurface() {
        if (!framegenActive || outputSurface == null || !outputSurface.isValid()) {
            return;
        }
        if (outputSurface == lastBoundOutputSurface
                && outputSurfaceWidth == lastBoundOutputWidth
                && outputSurfaceHeight == lastBoundOutputHeight) {
            return;
        }
        if (Looper.myLooper() == Looper.getMainLooper()) updateWindowRefreshRate();
        float targetRefreshRate = refreshWindow == null ? currentRefreshRate() : requestedWindowRate;
        requestOutputRefreshRate(outputDisplayView.getHolder().getSurface(), targetRefreshRate);
        NativeBridge.setOutputSurface(outputSurface, outputSurfaceWidth, outputSurfaceHeight);
        activeRefreshRate = currentRefreshRate();
        updatePacing();
        lastBoundOutputSurface = outputSurface;
        lastBoundOutputWidth = outputSurfaceWidth;
        lastBoundOutputHeight = outputSurfaceHeight;
        FrameGenLog.milestone(TAG, "FG LSFG output target refresh -> " + targetRefreshRate + "Hz");
    }

    private void applyOutputSurfaceBufferSize(int width, int height) {
        if (outputSurfaceTexture != null && width > 0 && height > 0) {
            outputSurfaceTexture.setDefaultBufferSize(width, height);
            outputSurfaceWidth = width;
            outputSurfaceHeight = height;
        }
    }

    private float currentRefreshRate() {
        Display display = outputDisplayView.getDisplay();
        float hz = display == null ? 0f : display.getRefreshRate();
        return hz > 1f ? hz : 60f;
    }

    private int contentRate() {
        return FrameMultiplier.targetRate(requestedMultiplier, requestedFps == 0 ? videoFps : requestedFps);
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
        float target = FrameMultiplier.preferredRateFor(requestedMultiplier,
                requestedFps == 0 ? videoFps : requestedFps, rates);
        for (int i = 0; i < modes.length; i++) {
            if (rates[i] == target && target > 0) return modes[i];
        }
        return current;
    }

    @Override
    protected void onWindowVisibilityChanged(int visibility) {
        super.onWindowVisibilityChanged(visibility);
        if (visibility == VISIBLE) updateWindowRefreshRate();
        else restoreWindowRefreshRate();
    }

    private void updateWindowRefreshRate() {
        if (!isAttachedToWindow() || getWindowVisibility() != VISIBLE
                || framegenUnavailable) return;
        int content = contentRate();
        if (refreshWindow != null && requestedContentRate == content) return;
        Context context = getContext();
        Activity activity = context instanceof ReactContext
                ? ((ReactContext) context).getCurrentActivity()
                : context instanceof Activity ? (Activity) context : null;
        if (activity == null || activity.isDestroyed()) return;

        // The native output Surface is an offscreen texture. Request the rate
        // on the actual window even when input comes only from a gamepad.
        Window window = activity.getWindow();
        WindowManager.LayoutParams attrs = window.getAttributes();
        if (refreshWindow == null) {
            if (attrs.preferredDisplayModeId != 0) return;
            previousWindowRate = attrs.preferredRefreshRate;
        } else if (window != refreshWindow || attrs.preferredDisplayModeId != requestedModeId
                || attrs.preferredRefreshRate != requestedWindowRate) {
            return;
        }
        Display.Mode mode = preferredMode();
        if (mode == null) return;
        requestedContentRate = content;
        if (refreshWindow != null && requestedModeId == mode.getModeId()) return;
        float target = mode.getRefreshRate();
        requestedModeId = mode.getModeId();
        requestedWindowRate = target;
        refreshWindow = window;
        attrs.preferredRefreshRate = target;
        attrs.preferredDisplayModeId = requestedModeId;
        window.setAttributes(attrs);
        // During a model change the old Surface may outlive the LSFG worker.
        // Keep the View, Window and Surface requests in sync even during startup.
        if (Build.VERSION.SDK_INT >= 35) {
            // Public API on Android 15+. This project still compiles against API 34.
            try {
                View.class.getMethod("setRequestedFrameRate", float.class).invoke(outputDisplayView, target);
            } catch (ReflectiveOperationException e) {
                Log.w(TAG, "View refresh request unavailable", e);
            }
        }
        requestOutputRefreshRate(outputDisplayView.getHolder().getSurface(), target);
    }

    private void restoreWindowRefreshRate() {
        Window window = refreshWindow;
        if (window == null) return;
        refreshWindow = null;
        requestedContentRate = 0;
        WindowManager.LayoutParams attrs = window.getAttributes();
        boolean ownedRate = attrs.preferredRefreshRate == requestedWindowRate;
        boolean ownedMode = attrs.preferredDisplayModeId == requestedModeId;
        if (ownedRate) attrs.preferredRefreshRate = previousWindowRate;
        if (ownedMode) attrs.preferredDisplayModeId = 0;
        if (ownedMode || ownedRate) window.setAttributes(attrs);
    }

    private void requestOutputRefreshRate(Surface surface, float refreshRate) {
        if (surface == null || !surface.isValid()
                || refreshRate <= 0f || Build.VERSION.SDK_INT < Build.VERSION_CODES.R) return;
        try {
            FrameGenLog.milestone(TAG, "FG surface request=" + refreshRate);
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                surface.setFrameRate(refreshRate, Surface.FRAME_RATE_COMPATIBILITY_DEFAULT,
                        Surface.CHANGE_FRAME_RATE_ONLY_IF_SEAMLESS);
            } else {
                surface.setFrameRate(refreshRate, Surface.FRAME_RATE_COMPATIBILITY_DEFAULT);
            }
        } catch (IllegalArgumentException | IllegalStateException e) {
            Log.w(TAG, "setFrameRate(" + refreshRate + "Hz) failed", e);
        }
    }

    private void restartFramegen() {
        int width = inputReader.getWidth();
        int height = inputReader.getHeight();
        teardownLsfg();
        maybeStartFramegen(width, height);
    }

    private void teardownLsfg() {
        stopFramegenDisplayMonitor();
        session++;
        bootstrapInProgress = false;
        framegenActive = false;
        allocatedMultiplier = currentMultiplier = pendingMultiplier = 0;
        FrameGenStatsModule.reportOutput(null);
        FrameGenStatsModule.reportMultiplier(0);
        LSFG_WORKER.execute(RTCFrameGenVideoView::destroyNativeContext);
        lastBoundOutputSurface = null;
        lastBoundOutputWidth = 0;
        lastBoundOutputHeight = 0;
        setFramegenDisplayActive(false);
    }

    private static void destroyNativeContext() {
        try {
            NativeBridge.setOutputSurface(null, 0, 0);
        } catch (Throwable t) {
            Log.w(TAG, "Failed to clear LSFG output surface", t);
        }
        try {
            NativeBridge.destroyContext();
        } catch (Throwable t) {
            Log.w(TAG, "Failed to destroy LSFG context", t);
        }
    }

    private void setFramegenDisplayActive(boolean active) {
        if (framegenDisplayActive != active) {
            framegenDisplayActive = active;
        }
        if (!pendingDisplayModeLayout) {
            pendingDisplayModeLayout = true;
            post(requestLayoutRunnable);
        }
    }

    @SuppressLint("WrongCall")
    private void requestRendererLayout() {
        inputRenderer.requestLayout();
        outputDisplayView.requestLayout();
        if (!ViewCompat.isInLayout(this)) {
            onLayout(false, getLeft(), getTop(), getRight(), getBottom());
        }
    }

    private void setScalingType(ScalingType scalingType) {
        synchronized (layoutSyncRoot) {
            if (this.scalingType == scalingType) {
                return;
            }
            this.scalingType = scalingType;
            inputRenderer.setScalingType(scalingType);
        }
        requestRendererLayout();
    }

    private float parseVideoAspectRatio(String format) {
        switch (format) {
            case "16:10":
                return 16f / 10f;
            case "18:9":
                return 18f / 9f;
            case "21:9":
                return 21f / 9f;
            case "4:3":
                return 4f / 3f;
            default:
                String[] parts = format.split(":");
                if (parts.length != 2) {
                    return 0f;
                }
                try {
                    float width = Float.parseFloat(parts[0]);
                    float height = Float.parseFloat(parts[1]);
                    if (width > 0f && height > 0f) {
                        return width / height;
                    }
                } catch (NumberFormatException ignored) {
                    // Ignore invalid ratio format.
                }
                return 0f;
        }
    }

    private void applyRendererLayoutAspectRatio(int layoutWidth, int layoutHeight) {
        float rendererLayoutAspectRatio = 0f;
        if (layoutWidth > 0 && layoutHeight > 0) {
            rendererLayoutAspectRatio = layoutWidth / (float) layoutHeight;
        }
        int currentVideoFormatMode;
        int currentFrameWidth;
        int currentFrameHeight;
        int currentFrameRotation;
        synchronized (layoutSyncRoot) {
            currentVideoFormatMode = videoFormatMode;
            currentFrameWidth = frameWidth;
            currentFrameHeight = frameHeight;
            currentFrameRotation = frameRotation;
        }
        if (currentVideoFormatMode == VIDEO_FORMAT_MODE_STRETCH) {
            rendererLayoutAspectRatio = (currentFrameWidth > 0 && currentFrameHeight > 0)
                    ? getCurrentFrameAspectRatio(currentFrameWidth, currentFrameHeight, currentFrameRotation)
                    : 0f;
        } else if (currentVideoFormatMode == VIDEO_FORMAT_MODE_FIXED_RATIO
                && currentFrameWidth > 0
                && currentFrameHeight > 0) {
            rendererLayoutAspectRatio = getCurrentFrameAspectRatio(
                    currentFrameWidth,
                    currentFrameHeight,
                    currentFrameRotation
            );
        }
        setSurfaceViewRendererLayoutAspectRatio(rendererLayoutAspectRatio);
    }

    private float getCurrentFrameAspectRatio(int frameWidth, int frameHeight, int frameRotation) {
        if (frameWidth <= 0 || frameHeight <= 0) {
            return 0f;
        }
        return (frameRotation % 180 == 0)
                ? frameWidth / (float) frameHeight
                : frameHeight / (float) frameWidth;
    }

    private void setSurfaceViewRendererLayoutAspectRatio(float aspectRatio) {
        if (!ensureEglLayoutAspectReflectionReady()) {
            return;
        }
        try {
            Object eglRenderer = surfaceViewRendererEglRendererField.get(inputRenderer);
            if (eglRenderer != null) {
                eglRendererSetLayoutAspectRatioMethod.invoke(eglRenderer, aspectRatio);
            }
        } catch (Throwable tr) {
            if (!eglLayoutAspectReflectionFailed) {
                eglLayoutAspectReflectionFailed = true;
                Log.w(TAG, "Failed to apply framegen renderer layout aspect ratio override.", tr);
            }
        }
    }

    private boolean ensureEglLayoutAspectReflectionReady() {
        synchronized (EGL_LAYOUT_ASPECT_REFLECTION_LOCK) {
            if (eglLayoutAspectReflectionReady) {
                return true;
            }
            try {
                surfaceViewRendererEglRendererField = SurfaceViewRenderer.class.getDeclaredField("eglRenderer");
                surfaceViewRendererEglRendererField.setAccessible(true);
                Class<?> eglRendererClass = Class.forName("org.webrtc.EglRenderer");
                eglRendererSetLayoutAspectRatioMethod = eglRendererClass.getMethod("setLayoutAspectRatio", float.class);
                eglLayoutAspectReflectionReady = true;
                return true;
            } catch (Throwable tr) {
                if (!eglLayoutAspectReflectionFailed) {
                    eglLayoutAspectReflectionFailed = true;
                    Log.w(TAG, "Unable to resolve EglRenderer#setLayoutAspectRatio reflection.", tr);
                }
                return false;
            }
        }
    }

    private synchronized Object getFallbackDrawer() {
        if (fallbackDrawer != null) {
            return fallbackDrawer;
        }
        try {
            Class<?> drawerClass = Class.forName("org.webrtc.GlRectDrawer");
            fallbackDrawer = drawerClass.getConstructor().newInstance();
            return fallbackDrawer;
        } catch (Throwable t) {
            Log.e(TAG, "Failed to create GlRectDrawer fallback", t);
            return null;
        }
    }

    private void invokeFallbackDrawer(String methodName, Object[] args) {
        Object drawer = getFallbackDrawer();
        if (drawer == null) {
            return;
        }
        try {
            Method target = findByNameAndArgCount(drawer.getClass(), methodName, args == null ? 0 : args.length);
            if (target == null) {
                return;
            }
            target.invoke(drawer, args == null ? new Object[0] : args);
        } catch (Throwable t) {
            Log.e(TAG, "Fallback drawer invocation failed: " + methodName, t);
        }
    }

    private Method findByNameAndArgCount(Class<?> clazz, String name, int argCount) {
        for (Method method : clazz.getMethods()) {
            if (method.getName().equals(name) && method.getParameterCount() == argCount) {
                return method;
            }
        }
        return null;
    }

    private synchronized void releaseDrawerResources() {
        try {
            exportProcessor.setExportSurface(null, 0, 0);
            exportProcessor.release();
        } catch (Throwable t) {
            Log.w(TAG, "Failed to release frame export processor", t);
        }
        FrameGenStatsModule.reportAutoFps(-1);
        exportProcessorInitialized = false;

        if (fallbackDrawer != null) {
            try {
                Method release = findByNameAndArgCount(fallbackDrawer.getClass(), "release", 0);
                if (release != null) {
                    release.invoke(fallbackDrawer);
                }
            } catch (Throwable t) {
                Log.w(TAG, "Failed to release fallback drawer", t);
            }
            fallbackDrawer = null;
        }
    }

    private int parseInt(String value, int fallback) {
        try {
            return Integer.parseInt(value);
        } catch (NumberFormatException e) {
            return fallback;
        }
    }
}
