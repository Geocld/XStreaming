package com.xstreaming.framegen;

import static org.junit.Assert.assertEquals;
import org.junit.Test;

public class FrameMultiplierTest {
    @Test public void prefersEvenPacingFor120Fps() {
        assertEquals(120f, FrameMultiplier.preferredRate(165, 60, 120, 90, 144), 0f);
        assertEquals(119.88f, FrameMultiplier.preferredRate(119.88f, 144), 0f);
        assertEquals(240f, FrameMultiplier.preferredRate(120, 240), 0f);
        assertEquals(144f, FrameMultiplier.preferredRate(60, 144), 0f);
        assertEquals(90f, FrameMultiplier.preferredRate(90, 60), 0f);
        assertEquals(0f, FrameMultiplier.preferredRate(0, Float.NaN), 0f);
    }

    @Test public void autoFollowsDetectedCadenceAndActiveDisplay() {
        float[] rates = {59.94f, 90, 119.88f, 144, 180, 240};
        int[] at30 = {2, 3, 4, 4, 4, 4};
        int[] at60 = {1, 1, 2, 2, 3, 4};
        for (int i = 0; i < rates.length; i++) {
            assertEquals(at30[i], FrameMultiplier.select(0, 30, rates[i]));
            assertEquals(at60[i], FrameMultiplier.select(0, 60, rates[i]));
        }
    }

    @Test public void explicitFactorsOverrideDisplayAndInput() {
        for (int n = 2; n <= 4; n++) {
            assertEquals(n, FrameMultiplier.select(n, 60, 60));
            assertEquals(n, FrameMultiplier.select(n, 30, 144));
        }
    }

    @Test public void missingOrInvalidSettingsUseSafeDefaults() {
        assertEquals(2, FrameMultiplier.select(5, 30, 0));
        assertEquals(1, FrameMultiplier.select(0, 0, Float.NaN));
    }
}
