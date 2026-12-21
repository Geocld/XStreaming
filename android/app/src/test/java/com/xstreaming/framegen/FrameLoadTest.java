package com.xstreaming.framegen;

import org.junit.Test;
import static org.junit.Assert.*;

public class FrameLoadTest {
    private final FrameLoad load = new FrameLoad();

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
