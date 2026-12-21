package com.xstreaming.wfg;

import com.facebook.react.bridge.Arguments;
import com.facebook.react.bridge.Promise;
import com.facebook.react.bridge.ReactApplicationContext;
import com.facebook.react.bridge.ReactContextBaseJavaModule;
import com.facebook.react.bridge.ReactMethod;
import com.facebook.react.bridge.WritableMap;

public final class WfgStatsModule extends ReactContextBaseJavaModule {
    private static volatile String backend = "wfg_balance";
    private static volatile String kernel = "WFG Balance";
    private static volatile String state = "bypass";
    private static volatile String failureReason = "";
    private static volatile boolean nativeContextReady;
    private static volatile int inputFps;
    private static volatile int detectedFps;

    public WfgStatsModule(ReactApplicationContext reactContext) {
        super(reactContext);
    }

    @Override
    public String getName() {
        return "WfgStatsModule";
    }

    public static void reportProfile(WfgProfile profile) {
        if (profile == WfgProfile.FAST) {
            backend = "wfg_fast";
            kernel = "WFG Fast";
        } else {
            backend = "wfg_balance";
            kernel = "WFG Balance";
        }
    }

    public static void reportState(String nextState, String reason) {
        state = nextState == null ? "inactive" : nextState;
        failureReason = "failed".equals(state) || "unsupported".equals(state)
                ? (reason == null ? "" : reason)
                : "";
    }

    public static void reportNativeContextReady(boolean ready) {
        nativeContextReady = ready;
    }

    public static void reportInput(int requested, int detected) {
        if (requested != inputFps || detected != detectedFps) {
            android.util.Log.i("RTCWfgVideoView", "WFG input=" + requested + " detected=" + detected);
            detectedFps = detected;
            inputFps = requested;
        }
    }

    @ReactMethod
    public void getStats(Promise promise) {
        WritableMap stats = Arguments.createMap();
        stats.putString("backend", backend);
        stats.putString("kernel", kernel);
        stats.putInt("multiplier", 2);
        int input = inputFps;
        stats.putBoolean("auto", input == 0);
        stats.putInt("inputFps", input);
        stats.putInt("detectedFps", input == 0 ? detectedFps : 0);

        try {
            boolean nativeFailed = nativeContextReady && WfgNativeBridge.isFailed();
            String nativeFailure = WfgNativeBridge.getFailureReason();
            if (nativeFailed) {
                state = "failed";
                if (failureReason.isEmpty()) {
                    failureReason = nativeFailure == null || nativeFailure.isEmpty()
                            ? "native"
                            : nativeFailure;
                }
            }
            stats.putDouble("uniqueCaptureCount", nativeContextReady
                    ? WfgNativeBridge.getCapturedFrameCount() : 0);
            stats.putDouble("generatedFrameCount", nativeContextReady
                    ? WfgNativeBridge.getGeneratedFrameCount() : 0);
            stats.putDouble("postedFrameCount", nativeContextReady
                    ? WfgNativeBridge.getPostedFrameCount() : 0);
        } catch (Throwable error) {
            state = "failed";
            if (failureReason.isEmpty()) {
                failureReason = "native_bridge";
            }
            stats.putDouble("uniqueCaptureCount", 0);
            stats.putDouble("generatedFrameCount", 0);
            stats.putDouble("postedFrameCount", 0);
        }

        stats.putString("state", state);
        stats.putString("failureReason", failureReason);
        promise.resolve(stats);
    }
}
