package com.xstreaming.wfg;

import android.os.Build;

public final class WfgRuntime {
    public static final int OK = 0;
    public static final int ERROR_UNSUPPORTED_ANDROID = 1;
    public static final int ERROR_INVALID_ARGUMENT = 2;
    public static final int ERROR_NATIVE_FAILURE = 4;

    private WfgRuntime() {
    }

    public static int initContext(
            int width,
            int height,
            WfgProfile profile,
            int targetFps,
            float refreshRate
    ) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) {
            return ERROR_UNSUPPORTED_ANDROID;
        }
        if (width <= 0 || height <= 0 || profile == null || targetFps <= 0 || refreshRate <= 0f) {
            return ERROR_INVALID_ARGUMENT;
        }
        try {
            return WfgNativeBridge.initContext(
                    width,
                    height,
                    profile.flowShortSide(),
                    targetFps,
                    refreshRate
            );
        } catch (Throwable error) {
            return ERROR_NATIVE_FAILURE;
        }
    }

    public static void destroyContext() {
        WfgNativeBridge.destroyContext();
    }
}
