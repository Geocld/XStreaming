package com.xstreaming.framegen;

import org.junit.Test;
import java.nio.ByteBuffer;
import java.util.Arrays;
import static org.junit.Assert.*;

public class FrameCadenceTest {
    private final FrameCadence detector = new FrameCadence(64);
    private long time = 1_000_000_000L;

    private void feed(int period, int hz) {
        byte[] pixels = new byte[64 * 4];
        for (int i = 0; i < 90; i++) {
            int value = period == 0 ? 40 : 40 + 18 * ((i / period) % 2);
            Arrays.fill(pixels, (byte) (value + i % 3));
            time += 1_000_000_000L / hz + (i % 3 - 1) * 3_000_000L;
            detector.sample(time, ByteBuffer.wrap(pixels));
        }
    }

    @Test public void tracksChangesAndHoldsOnStillScreens() {
        feed(0, 60);
        assertEquals(0, detector.fps());
        assertFalse(detector.dropAlternate());
        feed(2, 60);
        assertEquals(30, detector.fps());
        assertTrue(detector.dropAlternate());
        feed(0, 60);
        assertTrue(detector.dropAlternate());
        feed(1, 60);
        assertEquals(60, detector.fps());
        assertFalse(detector.dropAlternate());
        feed(2, 60);
        assertTrue(detector.dropAlternate());
    }

    @Test public void neverHalvesAnAlreadySlowStream() {
        feed(1, 30);
        assertEquals(30, detector.fps());
        assertFalse(detector.dropAlternate());
        feed(1, 60);
        assertEquals(60, detector.fps());
        assertFalse(detector.dropAlternate());
    }

    @Test public void longGapClearsEvidence() {
        feed(2, 60);
        time += 500_000_000L;
        feed(0, 60);
        assertEquals(0, detector.fps());
        assertFalse(detector.dropAlternate());
    }
}
