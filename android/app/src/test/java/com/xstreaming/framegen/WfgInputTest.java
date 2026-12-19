package com.xstreaming.framegen;

import org.junit.Test;
import java.nio.ByteBuffer;
import java.util.Arrays;
import static org.junit.Assert.*;

public class WfgInputTest {
    private final WfgInput input = new WfgInput();
    private final FrameTimeline timeline = new FrameTimeline(6);
    private final FrameCadence cadence = new FrameCadence(64);
    private long now = 1_000_000_000L;

    private int feed(int mode, int streamHz, int repeats) {
        int count = 0;
        for (int i = 0; i < 150; i++) {
            now += 1_000_000_000L / streamHz;
            if (input.begin(timeline, mode, now)) cadence.reset();
            byte[] pixels = new byte[64 * 4];
            Arrays.fill(pixels, (byte) (40 + 24 * ((i / repeats) % 2)));
            cadence.sample(now, ByteBuffer.wrap(pixels));
            if (input.submit(now / 1000, now, mode == 0 ? cadence : null, i > 60)) {
                FrameTimeline.Sample sample = timeline.acquire(now / 1000 * 1000);
                assertEquals(now, sample.timestampNs);
                if (i >= 90) count++;
            }
        }
        return count;
    }

    @Test public void autoFollowsGameplayMenuAndGameplayAgain() {
        assertEquals(30, feed(0, 60, 2));
        assertEquals(60, feed(0, 60, 1));
        assertEquals(30, feed(0, 60, 2));
    }

    @Test public void manualAndAutoNeverHalveNativeThirty() {
        assertEquals(60, feed(0, 30, 1));
        assertEquals(60, feed(30, 30, 1));
        assertEquals(30, feed(30, 60, 1));
        assertEquals(60, feed(60, 60, 2));
    }

    @Test public void queuedFrameKeepsItsIntervalAcrossLiveSwitch() {
        assertTrue(input.begin(timeline, 30, now));
        assertTrue(input.submit(100, now, null, true));
        now += 16_666_667L;
        assertTrue(input.begin(timeline, 60, now));
        assertTrue(input.submit(200, now, null, true));
        assertEquals(33_333_333L, timeline.acquire(100_000L).intervalNs);
        assertEquals(16_666_667L, timeline.acquire(200_000L).intervalNs);
    }

    @Test public void unknownInputHasBoundedWarmupAndFallback() {
        input.begin(timeline, 0, now);
        assertFalse(input.submit(100, now, cadence, false));
        assertTrue(input.submit(200, now + 1, null, false));
        assertTrue(input.submit(300, now + 2, cadence, true));
        assertTrue(input.submit(400, now + 750_000_000L, cadence, false));
        assertTrue(input.begin(new FrameTimeline(6), 0, now + 800_000_000L));
        assertFalse(input.submit(500, now + 800_000_000L, cadence, false));
    }
}
