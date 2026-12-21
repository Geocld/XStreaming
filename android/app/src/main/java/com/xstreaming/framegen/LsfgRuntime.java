package com.xstreaming.framegen;

import android.content.Context;
import android.os.Build;

import com.lsfg.android.session.NativeBridge;

import java.io.File;
import java.io.FileInputStream;
import java.security.MessageDigest;

public final class LsfgRuntime {
    private static final String TAG = "LsfgRuntime";
    public static volatile String activeKernel = "LSFG 4.0";

    public static File asset(Context context, LsfgAsset model) {
        return new File(new File(context.getFilesDir(), "framegen"), model.slot);
    }

    public static boolean imported(Context context, LsfgAsset model) {
        File dll = asset(context, model);
        return dll.isFile() && dll.length() == model.size;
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
        if (!imported(appContext, model)) {
            return new PrepareResult(false, model.required);
        }
        // The native reader verifies the exact bytes it will use before parsing.
        return new PrepareResult(true, "");
    }

    public static int initContext(Context context, int width, int height, int multiplier, FrameGenQuality quality, int pyramidMode, boolean mixed, boolean legacy, int guard) {
        return NativeBridge.initContext(
                width,
                height,
                multiplier,
                quality.flowScale,
                pyramidMode, mixed, legacy, guard,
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
                asset(context, LsfgAsset.forModel(legacy)).getAbsolutePath(),
                legacy ? null : context.getCodeCacheDir().getAbsolutePath());
    }

    public static String sha256(File file) throws Exception {
        MessageDigest digest = MessageDigest.getInstance("SHA-256");
        try (FileInputStream input = new FileInputStream(file)) {
            byte[] buffer = new byte[8192];
            int read;
            while ((read = input.read(buffer)) > 0) {
                digest.update(buffer, 0, read);
            }
        }
        byte[] hash = digest.digest();
        StringBuilder builder = new StringBuilder(hash.length * 2);
        for (byte b : hash) {
            builder.append(String.format("%02x", b));
        }
        return builder.toString();
    }
}
