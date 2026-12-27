package com.xstreaming.framegen;

import org.junit.Test;
import static org.junit.Assert.*;

public class FrameLoadTest {
    private final FrameLoad load = new FrameLoad();

    private static long[] sample(long id, double work, double queue, int skipped) {
        return new long[] {0, 0, 0, 0, Math.round(work * 60e6), 60, id,
                Math.round(queue * 60e6), skipped, 2, 16_666_667};
    }

    @Test public void missedPredictionsWarnWithoutForcingPassThrough() {
        load.select(2, 60, 165);
        long[] first = sample(1, 16, 5, 18);
        assertTrue(load.observeWindow(2, first, 1000));
        assertFalse(load.observeWindow(2, first, 1500));
        assertFalse(load.lastOverBudget());
        assertTrue(load.observeWindow(2, sample(2, 16, 5, 20), 2000));
        assertEquals(2, load.select(2, 60, 165));
        assertEquals("skipping", load.reason());
        assertTrue(load.lastOverBudget());
        assertTrue(load.observeWindow(2, sample(3, 15.28, 0.57, 0), 3000));
        assertEquals(2, load.select(2, 60, 165));
        assertNull(load.reason());
        assertFalse(load.lastOverBudget());
    }

    @Test public void overlayLoadDoesNotStartGameplayCooldown() {
        load.select(2, 60, 165);
        load.setFocused(false);
        assertFalse(load.observeWindow(2, sample(1, 17.05, 15.43, 0), 1000));
        assertEquals(2, load.select(2, 60, 165));
        assertFalse(load.observeWindow(2, sample(2, 14.99, 9.87, 0), 2000));
        assertEquals(1, load.select(2, 60, 165));
        assertEquals("queue", load.reason());
        load.setFocused(true);
        assertEquals(2, load.select(2, 60, 165));
        assertNull(load.reason());
        assertFalse(load.observeWindow(2, sample(3, 23, 19, 0), 3000));
        assertTrue(load.observeWindow(2, sample(4, 23, 19, 0), 4000));
        assertEquals(1, load.select(2, 60, 165));
        load.setFocused(false);
        load.setFocused(true);
        load.tick(18999);
        assertEquals(1, load.select(2, 60, 165));
        load.tick(19000);
        assertEquals(2, load.select(2, 60, 165));
    }

    @Test public void staleCadenceAndMultiplierCannotTriggerOverload() {
        load.select(2, 30, 165);
        assertFalse(load.observeWindow(2, sample(1, 45, 44, 0), 1000));
        assertEquals(2, load.select(2, 60, 165));
        assertFalse(load.observeWindow(2, sample(1, 45, 44, 0), 1500));
        assertFalse(load.observeWindow(3, sample(2, 45, 44, 0), 2000));
        assertEquals(2, load.select(2, 60, 165));
    }

    @Test public void distinguishOverloadFromRefreshAndClearOnRecovery() {
        assertEquals(2, load.select(2, 60, 60));
        load.observe(2, 20, 0, 100);
        assertEquals(1, load.select(2, 60, 60));
        assertEquals("processing", load.reason());
        load.tick(15100);
        assertEquals(2, load.select(2, 60, 60));
        assertNull(load.reason());
        load.observe(2, 8, 19, 16000);
        assertEquals(1, load.select(2, 60, 60));
        assertEquals("queue", load.reason());
        assertEquals(1, load.select(0, 60, 60));
        assertEquals("refresh", load.reason());
        assertEquals(2, load.select(2, 30, 60));
        assertNull(load.reason());
    }

    @Test public void transientTouchModeDoesNotRebuildTheContext() {
        assertEquals(120f, load.refresh(120f), 0);
        for (int i = 0; i < 5; i++) assertEquals(120f, load.refresh(60f), 0);
        assertEquals(120f, load.refresh(120f), 0);
        for (int i = 0; i < 6; i++) load.refresh(60f);
        assertEquals(60f, load.refresh(60f), 0);
        assertEquals(60f, load.refresh(90f), 0);
        assertEquals(60f, load.refresh(90f), 0);
        assertEquals(90f, load.refresh(90f), 0);
    }

    @Test public void onlyAutoTracksFilteredDisplayChanges() {
        assertEquals(4, load.select(0, 30, load.refresh(120)));
        for (int i = 0; i < 5; i++) assertEquals(4, load.select(0, 30, load.refresh(60)));
        assertEquals(2, load.select(0, 30, load.refresh(60)));
        assertEquals(3, load.select(3, 30, load.refresh(60)));
        assertEquals(4, load.select(4, 30, load.refresh(60)));
    }

    @Test public void manualTriplePacesOnlyAfterStablePanelChanges() {
        assertEquals(3, load.select(3, 60, load.refresh(165)));
        for (int i = 0; i < 5; ++i)
            assertEquals(6_060_606L, FrameMultiplier.pacingPeriodNs(load.refresh(120)));
        assertEquals(8_333_333L, FrameMultiplier.pacingPeriodNs(load.refresh(120)));
        assertEquals(3, load.select(3, 60, 120));
        assertEquals(2, load.select(0, 60, 120));
    }

    @Test public void tripleRecoversWithinCapacityAfterCooldownAndHealthyWindows() {
        assertEquals(3, load.select(0, 60, 165));
        int capacity = FrameMultiplier.capacity(0, 3, 165);
        load.observe(3, 20, 0, 1000);
        assertEquals(2, load.select(0, 60, 165));
        assertTrue(FrameMultiplier.canReuse(capacity, 2));
        assertEquals("processing", load.reason());
        load.observe(2, 8, 0, 3000);
        load.observe(2, 8, 0, 4000);
        load.observe(2, 8, 0, 15999);
        assertEquals(2, load.select(0, 60, 165));
        load.observe(2, 8, 0, 16000);
        assertEquals(3, load.select(0, 60, 165));
        assertTrue(FrameMultiplier.canReuse(capacity, 3));
        assertNull(load.reason());
    }

    @Test public void tolerateSpikesAndWaitForSustainedHeadroom() {
        assertEquals(4, load.select(4, 30, 120));
        load.observe(4, 34, 4, 0);
        assertEquals(4, load.select(4, 30, 120));
        load.observe(4, 34, 5, 2000);
        assertEquals(2, load.select(4, 30, 120));
        load.observe(2, 15, 0, 4000);
        load.observe(2, 15, 0, 6000);
        load.observe(2, 15, 0, 8000);
        assertEquals(2, load.select(4, 30, 120));
        load.observe(2, 15, 0, 18000);
        assertEquals(4, load.select(4, 30, 120));
    }

    @Test public void overloadedPassThroughCanRecoverWithoutProfiling() {
        assertEquals(2, load.select(0, 60, 120));
        load.observe(2, 23, 22, 4000);
        load.tick(18999);
        assertEquals(1, load.select(0, 60, 120));
        load.tick(19000);
        assertEquals(2, load.select(0, 60, 120));
        assertEquals(4, load.select(0, 30, 120));
    }
}
