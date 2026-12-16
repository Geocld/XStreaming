package com.xstreaming.framegen;

import org.junit.Test;

import static org.junit.Assert.*;

public class FrameGenQualityTest {
    @Test public void presetsSelectScaleAndShaderFamily() {
        float[] scales = {0.70f, 0.85f, 1.00f};
        for (int i = 0; i < scales.length; i++) {
            FrameGenQuality preset = FrameGenQuality.fromSetting(i);
            assertEquals(scales[i], preset.flowScale, 0f);
            assertEquals(i != 2, preset.performanceMode);
        }
    }

    @Test public void unknownValuesKeepOriginalPerformancePreset() {
        assertSame(FrameGenQuality.PERFORMANCE, FrameGenQuality.fromSetting(-1));
        assertSame(FrameGenQuality.PERFORMANCE, FrameGenQuality.fromSetting(3));
    }
}
