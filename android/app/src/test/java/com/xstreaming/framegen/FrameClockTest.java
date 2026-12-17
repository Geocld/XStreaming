package com.xstreaming.framegen;

import org.junit.Test;
import static org.junit.Assert.*;

public class FrameClockTest {
    private final FrameClock clock = new FrameClock();

    @Test public void delayedDrawKeepsMediaPhase() {
        long first = clock.sample(5_000_000_000L, 100_000_000L);
        assertEquals(16_666_667L, clock.sample(5_016_666_667L, 143_000_000L) - first);
        assertEquals(33_333_333L, clock.sample(5_033_333_333L, 144_000_000L) - first);
        assertTrue(clock.usingSource());
    }

    @Test public void fallbackAndResetCannotStallSampling() {
        assertEquals(10, clock.sample(0, 10));
        assertEquals(20, clock.sample(0, 20));
        assertEquals(30, clock.sample(600, 30));
        assertEquals(40, clock.sample(600, 40));
        assertFalse(clock.usingSource());
        assertTrue(clock.sample(100, 50) > 50_000_040L);
    }

    @Test public void imageReaderMatchesDrawTimeButDeliversSourceTime() {
        FrameTimeline timeline = new FrameTimeline(3);
        timeline.submit(20000, 30, 13000000L);
        timeline.submit(48000, 30, 46000000L);
        FrameTimeline.Sample sample = timeline.acquire(48000000L);
        assertEquals(2, sample.sequence);
        assertEquals(46000000L, sample.timestampNs);
    }
}
