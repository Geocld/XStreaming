package com.xstreaming.framegen;

public enum FrameGenQuality {
    PERFORMANCE(0.75f),
    BALANCED(0.85f),
    QUALITY(1.00f);

    public final float flowScale;

    FrameGenQuality(float flowScale) {
        this.flowScale = flowScale;
    }

    public static FrameGenQuality fromSetting(int value) {
        if (value == 0) return PERFORMANCE;
        if (value == 2) return QUALITY;
        return BALANCED;
    }
}
