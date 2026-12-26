package com.oney.WebRTCModule;

import android.opengl.EGL14;
import android.opengl.EGLConfig;
import android.opengl.EGLDisplay;

import com.xstreaming.framegen.FrameGenLog;

import org.webrtc.EglBase;
import org.webrtc.EglBase14;
import org.webrtc.RendererCommon;
import org.webrtc.SurfaceViewRenderer;

import java.lang.reflect.InvocationTargetException;
import java.util.function.Consumer;

/** The recordable surface is optional. Only attach a video sink after one renderer is ready. */
final class FrameGenRenderer {
    private FrameGenRenderer() {}

    // CONFIG_RECORDABLE alone can select RGBX_8888. The EGL surface then
    // initializes successfully, but the RGBA_8888 reader rejects its first frame.
    static int[] exportConfig() {
        return EglBase.configBuilder().setIsRecordable(true).setHasAlphaChannel(true)
                .createConfigAttributes();
    }

    interface DrawerInit {
        boolean initialize() throws ReflectiveOperationException;
    }

    static boolean initialize(SurfaceViewRenderer renderer, EglBase.Context context,
                              RendererCommon.RendererEvents events, DrawerInit init,
                              Runnable releaseDrawer) {
        return initialize(() -> supportsRecordable(context) && init.initialize(), () -> {
            try {
                renderer.release();
            } finally {
                releaseDrawer.run();
            }
        }, () -> renderer.init(context, events),
                error -> FrameGenLog.w("FrameGenRenderer", "EGL drawer initialization failed", error));
    }

    // WebRTC 124 starts a HandlerThread before choosing the EGL config. If the
    // config is missing, the renderer never owns that thread and cannot release it.
    // Query only the already initialized root display. Do not change its lifetime.
    private static boolean supportsRecordable(EglBase.Context context) {
        if (!(context instanceof EglBase14.Context)) return true;
        EGLDisplay display = EGL14.eglGetDisplay(EGL14.EGL_DEFAULT_DISPLAY);
        if (EGL14.EGL_NO_DISPLAY.equals(display)) return true;
        int[] count = new int[1];
        if (EGL14.eglChooseConfig(display, exportConfig(), 0,
                new EGLConfig[1], 0, 1, count, 0)) return count[0] > 0;
        // Some hosts reject EGL_RECORDABLE_ANDROID outright. For an inconclusive
        // probe, let WebRTC try its normal initialization.
        return EGL14.eglGetError() != EGL14.EGL_BAD_ATTRIBUTE;
    }

    static boolean initialize(DrawerInit init, Runnable release, Runnable plain,
                              Consumer<Throwable> log) {
        try {
            if (init.initialize()) return true;
        } catch (ReflectiveOperationException | RuntimeException | LinkageError error) {
            log.accept(error instanceof InvocationTargetException && error.getCause() != null
                    ? error.getCause() : error);
        }
        // Never hold a drawer lock across release(): WebRTC can invoke the
        // drawer's release callback on its own EGL thread and wait for it.
        release.run();
        try {
            plain.run();
        } catch (RuntimeException | LinkageError error) {
            release.run();
            throw error;
        }
        return false;
    }
}
