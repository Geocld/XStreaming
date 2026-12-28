package com.oney.WebRTCModule;

import android.graphics.PixelFormat;
import android.hardware.HardwareBuffer;
import android.media.ImageReader;
import android.os.Build;

import androidx.annotation.DoNotInline;
import androidx.annotation.RequiresApi;

/** RGBA export from the WebRTC GL drawer to LSFG and WFG. */
@RequiresApi(Build.VERSION_CODES.Q)
final class FrameGenImageReader {
    static final long USAGE = HardwareBuffer.USAGE_GPU_SAMPLED_IMAGE
            | HardwareBuffer.USAGE_GPU_COLOR_OUTPUT;

    private FrameGenImageReader() {}

    static ImageReader create(int width, int height, int maxImages) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            return Api33.create(width, height, maxImages);
        }
        return ImageReader.newInstance(width, height, PixelFormat.RGBA_8888, maxImages, USAGE);
    }

    // Keep Builder references out of classes loaded on Android 10–12L.
    @RequiresApi(Build.VERSION_CODES.TIRAMISU)
    private static final class Api33 {
        @DoNotInline
        static ImageReader create(int width, int height, int maxImages) {
            return new ImageReader.Builder(width, height)
                    .setDefaultHardwareBufferFormat(HardwareBuffer.RGBA_8888)
                    .setMaxImages(maxImages)
                    .setUsage(USAGE)
                    .build();
        }
    }
}
