package com.xstreaming.framegen;

import com.facebook.react.bridge.Arguments;
import com.facebook.react.bridge.Promise;
import com.facebook.react.bridge.ReactApplicationContext;
import com.facebook.react.bridge.ReactContextBaseJavaModule;
import com.facebook.react.bridge.ReactMethod;
import com.facebook.react.bridge.WritableMap;
import com.lsfg.android.session.NativeBridge;
import com.xstreaming.fsr.FsrVideoProcessor;

public class FrameGenStatsModule extends ReactContextBaseJavaModule {
    // Like the native counters, this describes the single active LSFG session.
    // Negative values carry the manual input rate. Non-negative values
    // carry the detector result (zero while it is warming up).
    private static volatile int inputMode = -1;
    private static volatile int multiplier;
    private static volatile float displayHz;
    private static volatile String limitReason;
    // A hint for the picker only. Never change a user's settings after a timing sample.
    private static volatile Boolean lastV4Overload;

    public static void reportLimit(String reason) {
        limitReason = reason;
    }

    public static void recordV4Timing(boolean overloaded) {
        lastV4Overload = overloaded;
    }

    @ReactMethod
    public void getPresetHints(Promise promise) {
        WritableMap hints = Arguments.createMap();
        hints.putBoolean("vulkan12", getReactApplicationContext().getPackageManager()
                .hasSystemFeature("android.hardware.vulkan.version", (1 << 22) | (2 << 12)));
        Lsfg31Backend backend = LsfgRuntime.active31;
        if ("".equals(outputStatus) && backend != null) {
            hints.putBoolean("activeClassic", backend == Lsfg31Backend.CLASSIC);
        }
        Boolean slow = lastV4Overload;
        if (slow != null) hints.putBoolean("overloaded", slow);
        promise.resolve(hints);
    }
    // null = waiting for output, empty = visible, otherwise a fallback reason.
    private static volatile String outputStatus;

    public static void reportOutput(String status) {
        outputStatus = status;
    }

    public static void reportMultiplier(int value) {
        if (value == 0) {
            limitReason = null;
            displayHz = 0;
        }
        multiplier = value;
    }

    public static void reportDisplayHz(float hz) {
        displayHz = hz;
    }

    public static void reportInputMode(int fps) {
        inputMode = fps;
    }

    public FrameGenStatsModule(ReactApplicationContext reactContext) {
        super(reactContext);
    }

    @Override
    public String getName() {
        return "FrameGenStatsModule";
    }

    @ReactMethod
    public void getStats(boolean includeFrameGen, Promise promise) {
        WritableMap stats = Arguments.createMap();
        stats.putString("fsrOutput", FsrVideoProcessor.recentOutput());
        if (!includeFrameGen) {
            promise.resolve(stats);
            return;
        }
        String output = outputStatus;
        if (output == null || !output.isEmpty()) {
            stats.putString("state", output == null ? "pending" : "failed");
            stats.putString("failureReason", output);
            promise.resolve(stats);
            return;
        }
        stats.putString("state", "active");
        stats.putString("kernel", LsfgRuntime.activeKernel);
        stats.putInt("multiplier", multiplier);
        stats.putDouble("displayHz", displayHz);
        stats.putString("limitReason", limitReason);
        int fps = inputMode;
        stats.putInt("inputFps", fps < -1 ? -fps : 0);
        stats.putBoolean("auto", fps >= 0);
        stats.putInt("detectedFps", Math.max(0, fps));
        try {
            stats.putDouble("generatedFrameCount", NativeBridge.getGeneratedFrameCount());
            stats.putDouble("postedFrameCount", NativeBridge.getPostedFrameCount());
            stats.putDouble("uniqueCaptureCount", NativeBridge.getUniqueCaptureCount());
            stats.putDouble("averageQueueMs", NativeBridge.getAverageQueueMs());
            stats.putDouble("averageLatencyMs", NativeBridge.getAverageLatencyMs());
        } catch (Throwable t) {
            stats.putString("state", "failed");
            stats.putString("failureReason", "LSFG stats unavailable");
            stats.putDouble("generatedFrameCount", 0);
            stats.putDouble("postedFrameCount", 0);
            stats.putDouble("uniqueCaptureCount", 0);
            stats.putDouble("averageQueueMs", 0);
            stats.putDouble("averageLatencyMs", 0);
        }
        promise.resolve(stats);
    }
}
