package com.xstreaming.gl;

import com.xstreaming.fsr.VideoProcessor;
import com.xstreaming.recording.GameRecorder;

import android.annotation.SuppressLint;
import android.content.Context;
import android.graphics.SurfaceTexture;
import android.opengl.EGL14;
import android.opengl.EGLExt;
import android.opengl.GLES11Ext;
import android.opengl.GLES20;
import android.opengl.GLSurfaceView;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.Surface;
import android.view.SurfaceHolder;

import androidx.annotation.NonNull;
import androidx.media3.common.util.GlUtil;
import androidx.media3.common.util.GlUtil.GlException;
import androidx.media3.common.util.UnstableApi;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.FloatBuffer;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicBoolean;

import javax.microedition.khronos.egl.EGL10;
import javax.microedition.khronos.egl.EGLConfig;
import javax.microedition.khronos.egl.EGLContext;
import javax.microedition.khronos.egl.EGLDisplay;
import javax.microedition.khronos.egl.EGLSurface;
import javax.microedition.khronos.opengles.GL10;

/**
 * GLSurfaceView 包装类，接收上游 SurfaceTexture 帧并交给 VideoProcessor 做二次处理。
 */
@SuppressLint("ViewConstructor")
@UnstableApi
public class VideoProcessingGLSurfaceView extends GLSurfaceView {

    public static final int EGL_PROTECTED_CONTENT_EXT = 0x32C0;
    public static final int EGL_RECORDABLE_ANDROID = 0x3142;
    private static final String TAG = "VideoProcessingGLView";

    private final VideoProcessor videoProcessor;
    private final SurfaceListener surfaceListener;
    private final boolean requireRecordableConfig;
    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private final VideoRenderer renderer = new VideoRenderer();
    private int measuredWidthPx;
    private int measuredHeightPx;
    private float surfacePixelScale = 1f;
    private boolean fixedSurfaceSizeEnabled = false;
    private int fixedSurfaceWidth;
    private int fixedSurfaceHeight;

    public VideoProcessingGLSurfaceView(
            Context context,
            boolean requireSecureContext,
            VideoProcessor videoProcessor,
            SurfaceListener surfaceListener
    ) {
        this(context, requireSecureContext, false, videoProcessor, surfaceListener);
    }

    public VideoProcessingGLSurfaceView(
            Context context,
            boolean requireSecureContext,
            boolean requireRecordableConfig,
            VideoProcessor videoProcessor,
            SurfaceListener surfaceListener
    ) {
        super(context);
        this.videoProcessor = videoProcessor;
        this.surfaceListener = surfaceListener;
        this.requireRecordableConfig = requireRecordableConfig;
        init(requireSecureContext);
    }

    private void init(boolean requireSecureContext) {
        setEGLContextClientVersion(2);
        setEGLConfigChooser(new ConfigChooser(requireRecordableConfig));
        setEGLContextFactory(new ContextFactory(requireSecureContext));
        setEGLWindowSurfaceFactory(new WindowSurfaceFactory(requireSecureContext));
        setRenderer(renderer);
        setRenderMode(RENDERMODE_WHEN_DIRTY);
    }

    /**
     * 设置 Surface 实际像素与 View 尺寸的比例，例如传入 1.5 表示强制以 1.5x 像素渲染。
     */
    public void setSurfacePixelScale(float scale) {
        float safeScale = Math.max(1f, scale);
        if (Math.abs(surfacePixelScale - safeScale) < 0.01f) {
            return;
        }
        surfacePixelScale = safeScale;
        fixedSurfaceSizeEnabled = false;
        applyPreferredSurfaceSize();
    }

    /**
     * 固定底层 Surface 的像素尺寸，如果传入 <=0 则恢复跟随布局。
     */
    public void setFixedSurfacePixelSize(int width, int height) {
        if (width > 0 && height > 0) {
            fixedSurfaceSizeEnabled = true;
            fixedSurfaceWidth = width;
            fixedSurfaceHeight = height;
        } else {
            fixedSurfaceSizeEnabled = false;
        }
        applyPreferredSurfaceSize();
    }

    /**
     * 提供给上层设置当前视频帧原始输入尺寸，供 FSR 计算使用。
     */
    public void setFrameInputSize(int width, int height) {
        renderer.setFrameSize(width, height);
    }

    @Override
    protected void onSizeChanged(int w, int h, int oldw, int oldh) {
        super.onSizeChanged(w, h, oldw, oldh);
        Log.v(TAG, "onSizeChanged...");
        measuredWidthPx = w;
        measuredHeightPx = h;
        applyPreferredSurfaceSize();
    }

    @Override
    protected void onDetachedFromWindow() {
        super.onDetachedFromWindow();
        queueEvent(() -> {
            renderer.release();
            videoProcessor.release();
        });
    }

    private void applyPreferredSurfaceSize() {
        Log.v(TAG, "applyPreferredSurfaceSize...");
        SurfaceHolder holder = getHolder();
        Log.v(TAG, "applyPreferredSurfaceSize holder..." + holder);
        if (holder == null) {
            return;
        }
        if (fixedSurfaceSizeEnabled && fixedSurfaceWidth > 0 && fixedSurfaceHeight > 0) {
            holder.setFixedSize(fixedSurfaceWidth, fixedSurfaceHeight);
            Log.i(TAG, "Apply fixed surface size: " + fixedSurfaceWidth + "x" + fixedSurfaceHeight);
            return;
        }
        if (surfacePixelScale > 1f && measuredWidthPx > 0 && measuredHeightPx > 0) {
            int scaledWidth = Math.round(measuredWidthPx * surfacePixelScale);
            int scaledHeight = Math.round(measuredHeightPx * surfacePixelScale);
            holder.setFixedSize(scaledWidth, scaledHeight);
            Log.i(TAG, "Apply pixel scale " + surfacePixelScale + " -> " + scaledWidth + "x" + scaledHeight);
        } else {
            holder.setSizeFromLayout();
        }
    }

    private volatile boolean asyncPresentation;

    public void setAsyncPresentation(boolean enabled) {
        asyncPresentation = enabled;
        requestRender();
    }

    private final class VideoRenderer implements Renderer {
        private boolean lastAsyncRequest;
        private boolean surfaceChanged;

        private final AtomicBoolean frameAvailable = new AtomicBoolean(false);
        private final AtomicBoolean pendingBufferSizeUpdate = new AtomicBoolean(false);
        private final float[] transformMatrix = new float[16];

        private SurfaceTexture inputSurfaceTexture;
        private int textureId;
        private boolean initialized = false;
        private long frameTimestampUs;
        private int frameWidth = -1;
        private int frameHeight = -1;
        private int surfaceWidth = -1;
        private int surfaceHeight = -1;

        private android.opengl.EGLSurface recorderEglSurface = EGL14.EGL_NO_SURFACE;
        private Surface boundRecorderSurface;
        private int recorderWidth;
        private int recorderHeight;
        private long lastRecorderPtsNs = -1L;
        private int recorderProgram;
        private int recorderPosLoc = -1;
        private int recorderTexLoc = -1;
        private int recorderMatrixLoc = -1;
        private int recorderSamplerLoc = -1;
        private FloatBuffer recorderQuadBuffer;
        private FloatBuffer recorderTexBuffer;

        void setFrameSize(int width, int height) {
            frameWidth = width;
            frameHeight = height;
            pendingBufferSizeUpdate.set(true);
            VideoProcessingGLSurfaceView.this.requestRender();
        }

        @Override
        public void onSurfaceCreated(GL10 gl, EGLConfig config) {
            destroyInputSurfaceTexture(true);
            try {
                textureId = GlUtil.createExternalTexture();
            } catch (GlException e) {
                Log.e(TAG, "Failed to create external texture", e);
            }
            Log.d(TAG, "GL surface created, textureId=" + textureId);
            inputSurfaceTexture = new SurfaceTexture(textureId);
            pendingBufferSizeUpdate.set(true);
            maybeUpdateInputSurfaceDefaultSize();
            inputSurfaceTexture.setOnFrameAvailableListener(surfaceTexture -> {
                frameAvailable.set(true);
                requestRender();
            });
            notifySurfaceAvailable(inputSurfaceTexture);
        }

        @Override
        public void onSurfaceChanged(GL10 gl, int width, int height) {
            // A recreated EGL surface starts at interval 1 even when the context survives.
            surfaceChanged = true;
            GLES20.glViewport(0, 0, width, height);
            surfaceWidth = width;
            surfaceHeight = height;
        }

        @Override
        public void onDrawFrame(GL10 gl) {
            // The EGL window is current here, unlike in UI-thread prop setters.
            boolean async = asyncPresentation;
            if (lastAsyncRequest != async || (surfaceChanged && async)) {
                int interval = async ? 0 : 1;
                if (EGL14.eglSwapInterval(EGL14.eglGetCurrentDisplay(), interval)) {
                    Log.i(TAG, "LSFG EGL swap interval=" + interval);
                } else {
                    Log.w(TAG, "LSFG EGL swap interval rejected: " + EGL14.eglGetError());
                }
                lastAsyncRequest = async;
            }
            surfaceChanged = false;
            if (!initialized) {
                initializeProcessor(gl);
            }
            if (surfaceWidth > 0 && surfaceHeight > 0) {
                videoProcessor.setSurfaceSize(surfaceWidth, surfaceHeight);
                surfaceWidth = -1;
                surfaceHeight = -1;
            }
            maybeUpdateInputSurfaceDefaultSize();

            boolean hasNewFrame = frameAvailable.compareAndSet(true, false);
            if (hasNewFrame) {
                SurfaceTexture surfaceTexture = inputSurfaceTexture;
                if (surfaceTexture != null) {
                    surfaceTexture.updateTexImage();
                    frameTimestampUs = surfaceTexture.getTimestamp() / 1000;
                    surfaceTexture.getTransformMatrix(transformMatrix);
                }
            }

            try {
                videoProcessor.draw(
                        textureId,
                        frameTimestampUs,
                        frameWidth,
                        frameHeight,
                        transformMatrix
                );
            } catch (GlException e) {
                throw new RuntimeException(e);
            }

            if (hasNewFrame && textureId != 0 && GameRecorder.getInstance().isSurfaceRecordingActive()) {
                renderToRecorderSurface();
            } else if (recorderEglSurface != EGL14.EGL_NO_SURFACE
                    && !GameRecorder.getInstance().isSurfaceRecordingActive()) {
                destroyRecorderSurface();
            }
        }

        private void initializeProcessor(GL10 gl) {
            String version = gl.glGetString(GL10.GL_VERSION);
            if (version == null) {
                version = "";
            }
            String cleaned = version.replace("OpenGL ES ", "");
            String[] parts = cleaned.split("[ .]");
            int major = parts.length > 0 ? parseInt(parts[0], 2) : 2;
            int minor = parts.length > 1 ? parseInt(parts[1], 0) : 0;
            String extensions = gl.glGetString(GL10.GL_EXTENSIONS);
            videoProcessor.initialize(major, minor, extensions != null ? extensions : "");
            initialized = true;
            Log.d(TAG, "VideoProcessor initialized, glVersion=" + major + "." + minor);
        }

        private int parseInt(String text, int fallback) {
            try {
                return Integer.parseInt(text);
            } catch (NumberFormatException e) {
                return fallback;
            }
        }

        void release() {
            destroyRecorderSurface();
            releaseRecorderProgram();
            destroyInputSurfaceTexture(true);
        }

        private void renderToRecorderSurface() {
            Surface targetSurface = GameRecorder.getInstance().getEncoderInputSurface();
            if (targetSurface == null || !targetSurface.isValid()) {
                destroyRecorderSurface();
                return;
            }
            android.opengl.EGLDisplay display = EGL14.eglGetCurrentDisplay();
            android.opengl.EGLContext context = EGL14.eglGetCurrentContext();
            if (display == EGL14.EGL_NO_DISPLAY || context == EGL14.EGL_NO_CONTEXT) {
                return;
            }

            if (recorderEglSurface == EGL14.EGL_NO_SURFACE || boundRecorderSurface != targetSurface) {
                destroyRecorderSurface();
                android.opengl.EGLConfig config = resolveCurrentEglConfig(display, context);
                if (config == null) {
                    return;
                }
                recorderEglSurface = EGL14.eglCreateWindowSurface(
                        display, config, targetSurface, new int[]{EGL14.EGL_NONE}, 0);
                if (recorderEglSurface == EGL14.EGL_NO_SURFACE) {
                    Log.w(TAG, "eglCreateWindowSurface failed for recorder: 0x"
                            + Integer.toHexString(EGL14.eglGetError()));
                    return;
                }
                boundRecorderSurface = targetSurface;
                int[] dims = new int[1];
                EGL14.eglQuerySurface(display, recorderEglSurface, EGL14.EGL_WIDTH, dims, 0);
                recorderWidth = dims[0];
                EGL14.eglQuerySurface(display, recorderEglSurface, EGL14.EGL_HEIGHT, dims, 0);
                recorderHeight = dims[0];
            }

            if (!ensureRecorderProgram()) {
                return;
            }

            android.opengl.EGLSurface prevDraw = EGL14.eglGetCurrentSurface(EGL14.EGL_DRAW);
            android.opengl.EGLSurface prevRead = EGL14.eglGetCurrentSurface(EGL14.EGL_READ);
            int[] prevViewport = new int[4];
            GLES20.glGetIntegerv(GLES20.GL_VIEWPORT, prevViewport, 0);

            if (!EGL14.eglMakeCurrent(display, recorderEglSurface, recorderEglSurface, context)) {
                Log.w(TAG, "eglMakeCurrent failed for recorder: 0x"
                        + Integer.toHexString(EGL14.eglGetError()));
                return;
            }

            try {
                int w = recorderWidth > 0 ? recorderWidth : Math.max(1, frameWidth);
                int h = recorderHeight > 0 ? recorderHeight : Math.max(1, frameHeight);
                GLES20.glViewport(0, 0, w, h);
                GLES20.glUseProgram(recorderProgram);

                GLES20.glActiveTexture(GLES20.GL_TEXTURE0);
                GLES20.glBindTexture(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, textureId);
                GLES20.glUniform1i(recorderSamplerLoc, 0);
                GLES20.glUniformMatrix4fv(recorderMatrixLoc, 1, false, transformMatrix, 0);

                recorderQuadBuffer.position(0);
                GLES20.glEnableVertexAttribArray(recorderPosLoc);
                GLES20.glVertexAttribPointer(recorderPosLoc, 2, GLES20.GL_FLOAT, false, 0, recorderQuadBuffer);

                recorderTexBuffer.position(0);
                GLES20.glEnableVertexAttribArray(recorderTexLoc);
                GLES20.glVertexAttribPointer(recorderTexLoc, 2, GLES20.GL_FLOAT, false, 0, recorderTexBuffer);

                GLES20.glDrawArrays(GLES20.GL_TRIANGLE_STRIP, 0, 4);

                GLES20.glDisableVertexAttribArray(recorderPosLoc);
                GLES20.glDisableVertexAttribArray(recorderTexLoc);
                GLES20.glBindTexture(GLES11Ext.GL_TEXTURE_EXTERNAL_OES, 0);
                GLES20.glUseProgram(0);

                long startNs = GameRecorder.getInstance().getRecordStartNs();
                long relNs = startNs > 0 ? Math.max(0L, System.nanoTime() - startNs) : 0L;
                // Spread bunched (generated + real) frame pairs evenly (~16.67ms apart)
                // in the recorded MP4 without delaying live on-screen presentation.
                long minStepNs = 16_666_667L;
                long ptsNs = (lastRecorderPtsNs >= 0)
                        ? Math.max(relNs, lastRecorderPtsNs + minStepNs)
                        : relNs;
                if (ptsNs > relNs + 50_000_000L) {
                    ptsNs = Math.max(relNs, lastRecorderPtsNs + 1_000_000L);
                }
                lastRecorderPtsNs = ptsNs;
                EGLExt.eglPresentationTimeANDROID(display, recorderEglSurface, ptsNs);
                EGL14.eglSwapBuffers(display, recorderEglSurface);
            } finally {
                EGL14.eglMakeCurrent(display, prevDraw, prevRead, context);
                GLES20.glViewport(prevViewport[0], prevViewport[1], prevViewport[2], prevViewport[3]);
            }
        }

        private android.opengl.EGLConfig resolveCurrentEglConfig(
                android.opengl.EGLDisplay display,
                android.opengl.EGLContext context
        ) {
            int[] configId = new int[1];
            if (!EGL14.eglQueryContext(display, context, EGL14.EGL_CONFIG_ID, configId, 0)) {
                return null;
            }
            int[] attribs = new int[]{
                    EGL14.EGL_CONFIG_ID, configId[0],
                    EGL14.EGL_NONE
            };
            android.opengl.EGLConfig[] configs = new android.opengl.EGLConfig[1];
            int[] numConfigs = new int[1];
            if (!EGL14.eglChooseConfig(display, attribs, 0, configs, 0, 1, numConfigs, 0)
                    || numConfigs[0] <= 0) {
                return null;
            }
            return configs[0];
        }

        private boolean ensureRecorderProgram() {
            if (recorderProgram != 0) {
                return true;
            }
            final String vs =
                    "attribute vec2 aPosition;\n"
                    + "attribute vec2 aTexCoord;\n"
                    + "uniform mat4 uTexMatrix;\n"
                    + "varying vec2 vTexCoord;\n"
                    + "void main() {\n"
                    + "  gl_Position = vec4(aPosition, 0.0, 1.0);\n"
                    + "  vTexCoord = (uTexMatrix * vec4(aTexCoord, 0.0, 1.0)).xy;\n"
                    + "}\n";
            final String fs =
                    "#extension GL_OES_EGL_image_external : require\n"
                    + "precision mediump float;\n"
                    + "uniform samplerExternalOES sTexture;\n"
                    + "varying vec2 vTexCoord;\n"
                    + "void main() {\n"
                    + "  gl_FragColor = texture2D(sTexture, vTexCoord);\n"
                    + "}\n";
            int vShader = compileShader(GLES20.GL_VERTEX_SHADER, vs);
            int fShader = compileShader(GLES20.GL_FRAGMENT_SHADER, fs);
            if (vShader == 0 || fShader == 0) {
                return false;
            }
            int prog = GLES20.glCreateProgram();
            GLES20.glAttachShader(prog, vShader);
            GLES20.glAttachShader(prog, fShader);
            GLES20.glLinkProgram(prog);
            GLES20.glDeleteShader(vShader);
            GLES20.glDeleteShader(fShader);

            int[] linked = new int[1];
            GLES20.glGetProgramiv(prog, GLES20.GL_LINK_STATUS, linked, 0);
            if (linked[0] == 0) {
                GLES20.glDeleteProgram(prog);
                return false;
            }
            recorderProgram = prog;
            recorderPosLoc = GLES20.glGetAttribLocation(prog, "aPosition");
            recorderTexLoc = GLES20.glGetAttribLocation(prog, "aTexCoord");
            recorderMatrixLoc = GLES20.glGetUniformLocation(prog, "uTexMatrix");
            recorderSamplerLoc = GLES20.glGetUniformLocation(prog, "sTexture");

            float[] quad = {-1f, -1f, 1f, -1f, -1f, 1f, 1f, 1f};
            float[] tex = {0f, 0f, 1f, 0f, 0f, 1f, 1f, 1f};
            recorderQuadBuffer = ByteBuffer.allocateDirect(quad.length * 4)
                    .order(ByteOrder.nativeOrder()).asFloatBuffer().put(quad);
            recorderTexBuffer = ByteBuffer.allocateDirect(tex.length * 4)
                    .order(ByteOrder.nativeOrder()).asFloatBuffer().put(tex);
            return true;
        }

        private int compileShader(int type, String source) {
            int shader = GLES20.glCreateShader(type);
            GLES20.glShaderSource(shader, source);
            GLES20.glCompileShader(shader);
            int[] compiled = new int[1];
            GLES20.glGetShaderiv(shader, GLES20.GL_COMPILE_STATUS, compiled, 0);
            if (compiled[0] == 0) {
                GLES20.glDeleteShader(shader);
                return 0;
            }
            return shader;
        }

        private void destroyRecorderSurface() {
            if (recorderEglSurface != EGL14.EGL_NO_SURFACE) {
                android.opengl.EGLDisplay display = EGL14.eglGetCurrentDisplay();
                if (display != EGL14.EGL_NO_DISPLAY) {
                    EGL14.eglDestroySurface(display, recorderEglSurface);
                }
                recorderEglSurface = EGL14.EGL_NO_SURFACE;
            }
            boundRecorderSurface = null;
            recorderWidth = 0;
            recorderHeight = 0;
            lastRecorderPtsNs = -1L;
        }

        private void releaseRecorderProgram() {
            if (recorderProgram != 0) {
                GLES20.glDeleteProgram(recorderProgram);
                recorderProgram = 0;
            }
        }

        private void maybeUpdateInputSurfaceDefaultSize() {
            if (!pendingBufferSizeUpdate.get()) {
                return;
            }
            SurfaceTexture surfaceTexture = inputSurfaceTexture;
            if (surfaceTexture == null || frameWidth <= 0 || frameHeight <= 0) {
                return;
            }
            surfaceTexture.setDefaultBufferSize(frameWidth, frameHeight);
            pendingBufferSizeUpdate.set(false);
            Log.i(TAG, "Input SurfaceTexture default size -> " + frameWidth + "x" + frameHeight);
        }

        private void notifySurfaceAvailable(SurfaceTexture surfaceTexture) {
            Log.d(TAG, "Input SurfaceTexture available");
            mainHandler.post(() -> surfaceListener.onInputSurfaceAvailable(surfaceTexture));
        }

        private void destroyInputSurfaceTexture(boolean notifyListener) {
            SurfaceTexture oldSurfaceTexture = inputSurfaceTexture;
            if (oldSurfaceTexture != null) {
                if (notifyListener) {
                    notifySurfaceDestroyedBlocking();
                }
                oldSurfaceTexture.release();
                inputSurfaceTexture = null;
            }
            if (textureId != 0) {
                GLES20.glDeleteTextures(1, new int[]{textureId}, 0);
                textureId = 0;
            }
            frameAvailable.set(false);
        }

        private void notifySurfaceDestroyedBlocking() {
            if (Looper.myLooper() == Looper.getMainLooper()) {
                surfaceListener.onInputSurfaceDestroyed();
                return;
            }
            CountDownLatch latch = new CountDownLatch(1);
            mainHandler.post(() -> {
                surfaceListener.onInputSurfaceDestroyed();
                latch.countDown();
            });
            try {
                latch.await(300, TimeUnit.MILLISECONDS);
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
            }
        }
    }

    private static final class ContextFactory implements EGLContextFactory {

        private final boolean requireSecure;

        ContextFactory(boolean requireSecure) {
            this.requireSecure = requireSecure;
        }

        @Override
        public EGLContext createContext(EGL10 egl, EGLDisplay display, EGLConfig eglConfig) {
            int[] attrs = new int[]{
                    EGL14.EGL_CONTEXT_CLIENT_VERSION, 3,
                    EGL14.EGL_NONE
            };
            if (requireSecure) {
                attrs = new int[]{
                        EGL14.EGL_CONTEXT_CLIENT_VERSION, 3,
                        EGL_PROTECTED_CONTENT_EXT, EGL14.EGL_TRUE,
                        EGL14.EGL_NONE
                };
            }
            EGLContext context = egl.eglCreateContext(display, eglConfig, EGL10.EGL_NO_CONTEXT, attrs);
            if (context == null || EGL14.eglGetError() != EGL14.EGL_SUCCESS) {
                if (context != null) {
                    egl.eglDestroyContext(display, context);
                }
                int[] fallbackAttrs = new int[]{
                        EGL14.EGL_CONTEXT_CLIENT_VERSION, 2,
                        EGL14.EGL_NONE
                };
                context = egl.eglCreateContext(display, eglConfig, EGL10.EGL_NO_CONTEXT, fallbackAttrs);
            }
            return context;
        }

        @Override
        public void destroyContext(EGL10 egl, EGLDisplay display, EGLContext context) {
            egl.eglDestroyContext(display, context);
        }
    }

    private static final class ConfigChooser implements EGLConfigChooser {

        private final boolean requireRecordableConfig;

        ConfigChooser(boolean requireRecordableConfig) {
            this.requireRecordableConfig = requireRecordableConfig;
        }

        @Override
        public EGLConfig chooseConfig(EGL10 egl, EGLDisplay display) {
            int[] attrs = buildAttribs(requireRecordableConfig);
            int[] numConfigs = new int[1];
            if (!egl.eglChooseConfig(display, attrs, null, 0, numConfigs) || numConfigs[0] <= 0) {
                if (!requireRecordableConfig) {
                    return null;
                }
                attrs = buildAttribs(false);
                if (!egl.eglChooseConfig(display, attrs, null, 0, numConfigs) || numConfigs[0] <= 0) {
                    return null;
                }
            }

            EGLConfig[] configs = new EGLConfig[numConfigs[0]];
            if (!egl.eglChooseConfig(display, attrs, configs, configs.length, numConfigs) || numConfigs[0] <= 0) {
                return null;
            }
            return configs[0];
        }

        private int[] buildAttribs(boolean recordable) {
            if (recordable) {
                return new int[]{
                        EGL10.EGL_RED_SIZE, 8,
                        EGL10.EGL_GREEN_SIZE, 8,
                        EGL10.EGL_BLUE_SIZE, 8,
                        EGL10.EGL_ALPHA_SIZE, 8,
                        EGL10.EGL_DEPTH_SIZE, 0,
                        EGL10.EGL_STENCIL_SIZE, 0,
                        EGL10.EGL_RENDERABLE_TYPE, 4,
                        EGL_RECORDABLE_ANDROID, 1,
                        EGL10.EGL_NONE
                };
            }
            return new int[]{
                    EGL10.EGL_RED_SIZE, 8,
                    EGL10.EGL_GREEN_SIZE, 8,
                    EGL10.EGL_BLUE_SIZE, 8,
                    EGL10.EGL_ALPHA_SIZE, 8,
                    EGL10.EGL_DEPTH_SIZE, 0,
                    EGL10.EGL_STENCIL_SIZE, 0,
                    EGL10.EGL_RENDERABLE_TYPE, 4,
                    EGL10.EGL_NONE
            };
        }
    }

    private static final class WindowSurfaceFactory implements EGLWindowSurfaceFactory {

        private final boolean requireSecure;

        WindowSurfaceFactory(boolean requireSecure) {
            this.requireSecure = requireSecure;
        }

        @Override
        public EGLSurface createWindowSurface(EGL10 egl, EGLDisplay display, EGLConfig config, Object nativeWindow) {
            int[] attribList = requireSecure
                    ? new int[]{EGL_PROTECTED_CONTENT_EXT, EGL14.EGL_TRUE, EGL10.EGL_NONE}
                    : new int[]{EGL10.EGL_NONE};
            return egl.eglCreateWindowSurface(display, config, nativeWindow, attribList);
        }

        @Override
        public void destroySurface(EGL10 egl, EGLDisplay display, EGLSurface surface) {
            egl.eglDestroySurface(display, surface);
        }
    }

    public interface SurfaceListener {
        void onInputSurfaceAvailable(@NonNull SurfaceTexture surfaceTexture);

        void onInputSurfaceDestroyed();
    }
}
