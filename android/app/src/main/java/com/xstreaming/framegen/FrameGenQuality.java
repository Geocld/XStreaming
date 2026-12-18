package com.xstreaming.framegen;

public enum FrameGenQuality {
    PERFORMANCE(0.70f, true),
    BALANCED(0.85f, true),
    QUALITY(1.00f, false);

    public final float flowScale;
    public final boolean performanceMode;

    FrameGenQuality(float flowScale, boolean performanceMode) {
        this.flowScale = flowScale;
        this.performanceMode = performanceMode;
    }

    // Precision is independent of the shader family and optical flow scale.
    public static final boolean DEFAULT_FP16 = true;

    public static FrameGenQuality fromSetting(int value) {
        if (value == 0) return PERFORMANCE;
        if (value == 2) return QUALITY;
        return BALANCED;
    }
}
