package com.xstreaming.framegen;

import org.junit.Test;

import static org.junit.Assert.*;

public class FrameGenQualityTest {
    @Test public void presetsSelectScale() {
        float[] scales = {0.75f, 0.85f, 1.00f};
        for (int i = 0; i < scales.length; i++) {
            FrameGenQuality preset = FrameGenQuality.fromSetting(i);
            assertEquals(scales[i], preset.flowScale, 0f);
        }
    }

    @Test public void unknownValuesUseBalancedPreset() {
        assertSame(FrameGenQuality.BALANCED, FrameGenQuality.fromSetting(-1));
        assertSame(FrameGenQuality.BALANCED, FrameGenQuality.fromSetting(3));
    }
}
