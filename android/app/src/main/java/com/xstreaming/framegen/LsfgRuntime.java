package com.xstreaming.framegen;

import android.content.Context;
import android.os.Build;

import com.lsfg.android.session.NativeBridge;

import java.io.File;

public final class LsfgRuntime {
    private static final String TAG = "LsfgRuntime";
    public static volatile Lsfg31Backend active31;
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

    public static Lsfg31Backend preference(Context context) {
        String name = context.getSharedPreferences("lsfg", Context.MODE_PRIVATE)
                .getString("backend31", "AUTO");
        try {
            return Lsfg31Backend.valueOf(name);
        } catch (IllegalArgumentException ignored) {
            return Lsfg31Backend.AUTO;
        }
    }

    public static Lsfg31Backend[] candidates(Context context) {
        boolean dedicated = imported(context, LsfgAsset.V31);
        boolean classic = imported(context, LsfgAsset.V4)
                && LsfgAsset.hasClassic(asset(context, LsfgAsset.V4));
        return preference(context).candidates(dedicated, classic);
    }

    public static boolean available(Context context, boolean legacy) {
        return legacy ? candidates(context).length > 0 : imported(context, LsfgAsset.V4);
    }

    private static final int STREAM_TARGET_FPS_CAP = 0;
    private static final float STREAM_EMA_ALPHA = 0.2f;
    private static final float STREAM_OUTLIER_RATIO = 3.0f;
    private static final float STREAM_VSYNC_SLACK_MS = 1.5f;
    public static final int STREAM_QUEUE_DEPTH = 2;

    private LsfgRuntime() {
    }

    public static final class PrepareResult {
        public final Lsfg31Backend[] order;
        public final boolean ready;
        public final String message;

        PrepareResult(String message, Lsfg31Backend... order) {
            this.order = order;
            this.ready = order.length > 0;
            this.message = message;
        }
    }

    public static synchronized PrepareResult ensureReady(Context context, boolean legacy) {
        if (context == null) {
            return new PrepareResult("Context unavailable");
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
            return new PrepareResult("Android 10+ required");
        }

        if (!legacy) return imported(appContext, LsfgAsset.V4)
                ? new PrepareResult("", Lsfg31Backend.VULKAN)
                : new PrepareResult(LsfgAsset.V4.required);

        Lsfg31Backend[] order = candidates(appContext);
        if (order.length > 0) return new PrepareResult("", order);
        LsfgAsset model = LsfgAsset.forModel(preference(appContext) == Lsfg31Backend.VULKAN);
        return new PrepareResult(model.required);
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
