package com.xstreaming.framegen;

import android.content.Context;
import android.os.Build;

import com.lsfg.android.session.NativeBridge;

import java.io.File;

public final class LsfgRuntime {
    private static final String TAG = "LsfgRuntime";
    public static volatile String activeKernel = "LSFG 4.0";

    public static File asset(Context context, LsfgAsset model) {
        return new File(new File(context.getFilesDir(), "framegen"), model.slot);
    }

    public static boolean imported(Context context, LsfgAsset model) {
        File dll = asset(context, model);
        return dll.isFile()
                && model.acceptsStoredSize(dll.length())
                && model.acceptsContents(dll);
    }

    public static boolean hasClassic(Context context) {
        File dll = asset(context, LsfgAsset.V4);
        return imported(context, LsfgAsset.V4) && LsfgAsset.hasClassic(dll);
    }

    public static boolean useClassic(Context context) {
        return hasClassic(context) && (!imported(context, LsfgAsset.V31)
                || context.getSharedPreferences("lsfg", Context.MODE_PRIVATE)
                        .getBoolean("preferClassic", false));
    }

    public static boolean available(Context context, boolean legacy) {
        return imported(context, LsfgAsset.forModel(legacy)) || (legacy && hasClassic(context));
    }

    private static final int STREAM_TARGET_FPS_CAP = 0;
    private static final float STREAM_EMA_ALPHA = 0.2f;
    private static final float STREAM_OUTLIER_RATIO = 3.0f;
    private static final float STREAM_VSYNC_SLACK_MS = 1.5f;
    public static final int STREAM_QUEUE_DEPTH = 2;

    private LsfgRuntime() {
    }

    public static final class PrepareResult {
        public final boolean ready;
        public final String message;

        PrepareResult(boolean ready, String message) {
            this.ready = ready;
            this.message = message;
        }
    }

    public static synchronized PrepareResult ensureReady(Context context, boolean legacy) {
        if (context == null) {
            return new PrepareResult(false, "Context unavailable");
        }

        Context appContext = context.getApplicationContext();
        FrameGenLog.init(appContext);
        try {
            FrameGenLog.i(TAG, "native=" + NativeBridge.nativeVersion());
        } catch (Throwable t) {
            FrameGenLog.w(TAG, "nativeVersion failed", t);
        }
        FrameGenLog.i(
                TAG,
                "ensureReady sdk=" + Build.VERSION.SDK_INT
                        + " device=" + Build.MANUFACTURER + "/" + Build.MODEL
        );

        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.Q) {
            return new PrepareResult(false, "Android 10+ required");
        }

        LsfgAsset model = LsfgAsset.forModel(legacy);
        if (!available(appContext, legacy)) {
            return new PrepareResult(false, model.required);
        }
        // The native reader verifies the exact bytes it will use before parsing.
        return new PrepareResult(true, "");
    }

    public static int initContext(Context context, int width, int height, int multiplier, FrameGenQuality quality, int pyramidMode, boolean mixed, boolean legacy, boolean classic, int guard) {
        return NativeBridge.initContext(
                width,
                height,
                multiplier,
                quality.flowScale,
                pyramidMode, mixed, legacy, classic, guard,
                false,
                false,
                0,
                1,
                0.5f,
                1.0f,
                0.0f,
                false,
                false,
                0,
                0.5f,
                0.5f,
                0.0f,
                0.0f,
                false,
                1,
                0,
                1.0f,
                0.5f,
                0.5f,
                STREAM_TARGET_FPS_CAP,
                STREAM_EMA_ALPHA,
                STREAM_OUTLIER_RATIO,
                STREAM_VSYNC_SLACK_MS,
                STREAM_QUEUE_DEPTH,
                asset(context, LsfgAsset.forModel(legacy && !classic)).getAbsolutePath(),
                legacy ? null : context.getCodeCacheDir().getAbsolutePath());
    }

}
