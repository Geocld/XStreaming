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

    @Test public void alignsManualTripleToThirtyFpsContent() {
        float[] modes = {60, 90, 120, 144, 165};
        assertEquals(90f, FrameMultiplier.preferredRateFor(3, 30, modes), 0f);
        assertEquals(89.91f, FrameMultiplier.preferredRateFor(3, 30, 89.91f, 120), 0f);
        assertEquals(180f, FrameMultiplier.preferredRateFor(3, 30, 90, 120, 180), 0f);
        assertEquals(120f, FrameMultiplier.preferredRateFor(3, 30, 60, 120), 0f);
        assertEquals(120f, FrameMultiplier.preferredRateFor(3, 60, modes), 0f);
        assertEquals(120f, FrameMultiplier.preferredRateFor(0, 30, modes), 0f);
        assertEquals(120f, FrameMultiplier.preferredRateFor(4, 30, modes), 0f);
    }

    @Test public void reuseOnlyCompatibleInterpolationTimes() {
        assertEquals(4, FrameMultiplier.capacity(0, 2, 119.88f));
        assertEquals(4, FrameMultiplier.capacity(4, 2, 120));
        assertEquals(2, FrameMultiplier.capacity(2, 2, 120));
        assertEquals(2, FrameMultiplier.capacity(0, 1, 60));
        assertEquals(3, FrameMultiplier.capacity(0, 3, 120));
        for (int capacity = 2; capacity <= 4; capacity++) {
            for (int next = 1; next <= 4; next++) {
                assertEquals(capacity % next == 0, FrameMultiplier.canReuse(capacity, next));
            }
        }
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

    @Test public void shortRefreshDipsCanUseTheMidpointWithoutRebuilds() {
        assertEquals(2, FrameMultiplier.transientLimit(4, 4, 30, 60));
        assertEquals(2, FrameMultiplier.transientLimit(4, 4, 30, 90));
        assertEquals(4, FrameMultiplier.transientLimit(4, 4, 30, 119.88f));
        assertEquals(1, FrameMultiplier.transientLimit(4, 4, 60, 60));
        assertEquals(3, FrameMultiplier.transientLimit(3, 3, 30, 60));
        assertEquals(2, FrameMultiplier.transientLimit(4, 2, 30, 120));
    }

    @Test public void explicitFactorsRespectActiveDisplayAndInput() {
        for (int n = 2; n <= 4; n++) {
            assertEquals(1, FrameMultiplier.select(n, 60, 60));
            assertEquals(2, FrameMultiplier.select(n, 30, 60));
            assertEquals(2, FrameMultiplier.select(n, 60, 120));
            assertEquals(n, FrameMultiplier.select(n, 30, 144));
        }
    }

    @Test public void missingOrInvalidSettingsUseSafeDefaults() {
        assertEquals(2, FrameMultiplier.select(5, 30, 0));
        assertEquals(1, FrameMultiplier.select(0, 0, Float.NaN));
    }
}
