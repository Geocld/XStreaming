package com.xstreaming.wfg;

import android.hardware.HardwareBuffer;
import android.view.Surface;

public final class WfgNativeBridge {
    static {
        System.loadLibrary("wfg-android");
    }

    private WfgNativeBridge() {
    }

    public static native int initContext(
            int width,
            int height,
            int flowShortSide,
            int targetFps,
            float refreshRate
    );

    public static native void setOutputSurface(Surface surface, int width, int height);

    public static native boolean pushFrame(
            HardwareBuffer hardwareBuffer,
            long timestampNs,
            long intervalNs
    );

    public static native boolean isFailed();

    public static native long getCapturedFrameCount();

    public static native long getGeneratedFrameCount();

    public static native long getPostedFrameCount();

    public static native String getFailureReason();

    public static native void destroyContext();
}
