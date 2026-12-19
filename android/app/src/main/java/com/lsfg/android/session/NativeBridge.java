package com.lsfg.android.session;

import android.hardware.HardwareBuffer;
import android.view.Surface;

public final class NativeBridge {
    static {
        System.loadLibrary("lsfg-android");
    }

    private NativeBridge() {
    }

    public static native String nativeVersion();

    public static native void initCrashReporter(String crashPath, String logPath);

    public static native void setVerboseLogging(boolean enabled);

    public static native int extractShaders(String dllPath, String dllSha256, String cacheDir);

    public static native int probeShaders(String cacheDir);

    public static native boolean isFramegenFp16Supported(String cacheDir);

    // Read immediately after a failed initContext on the same worker.
    public static native String getInitError();

    public static native void setFrameFlowGuard(boolean enabled);

    public static native int initContext(
            String cacheDir,
            int width,
            int height,
            int multiplier,
            float flowScale,
            boolean performance,
            boolean hdr,
            boolean antiArtifacts,
            boolean framegenFp16,
            boolean npuPostProcessing,
            int npuPreset,
            int npuUpscaleFactor,
            float npuAmount,
            float npuRadius,
            float npuThreshold,
            boolean npuFp16,
            boolean cpuPostProcessing,
            int cpuPreset,
            float cpuStrength,
            float cpuSaturation,
            float cpuVibrance,
            float cpuVignette,
            boolean gpuPostProcessing,
            int gpuStage,
            int gpuMethod,
            float gpuUpscaleFactor,
            float gpuSharpness,
            float gpuStrength,
            int targetFpsCap,
            float emaAlpha,
            float outlierRatio,
            float vsyncSlackMs,
            int queueDepth,
            String vulkanDll
    );

    public static native void setOutputSurface(Surface surface, int w, int h);

    // True transfers the Image lease to native, including when it immediately
    // discards the input. False leaves release with the caller.
    public static native boolean pushFrame(HardwareBuffer hardwareBuffer, long timestampNs,
                                           long intervalNs, long sequence, Runnable release);

    public static native void setVsyncPeriodNs(long periodNs);

    public static native void setOutputMultiplier(int multiplier);

    // 30fps input mode must disable the anti-artifact luma-delta gate: real
    // frames 33ms apart exceed its threshold and would suppress every
    // generated frame (observed as rawFps=60 / generatedFps=0).
    public static native void setAntiArtifacts(boolean enabled);

    public static native void setBypass(boolean bypass);

    public static native long getGeneratedFrameCount();

    public static native long getPostedFrameCount();

    public static native long getUniqueCaptureCount();

    public static native int getProfileWindowNs(long[] window);

    public static native double getAverageQueueMs();

    public static native double getAverageLatencyMs();

    public static native void destroyContext();
}
