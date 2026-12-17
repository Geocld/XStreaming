package com.xstreaming.framegen;

import org.junit.Test;
import static org.junit.Assert.*;

public class FrameSamplerTest {
    private final FrameSampler sampler = new FrameSampler();

    @Test public void lateDuplicateCannotReplaceTheNextUniqueFrame() {
        // A A B B C C with a one-vsync delay on each second copy.
        for (int i = 0; i < 120; i++) {
            long gameTick = i * 1_000_000_000L / 30;
            assertTrue(sampler.accept(gameTick, true));
            assertFalse(sampler.accept(gameTick + 25_000_000L, true));
        }
    }

    @Test public void toleratesJitterAndMissingDuplicate() {
        for (int i = 0; i < 120; i++) {
            if (i == 11) continue;
            long ns = i * 1_000_000_000L / 60 + (i % 3) * 2_000_000L;
            assertEquals("tick " + i, i % 2 == 0, sampler.accept(ns, true));
        }
    }

    @Test public void usesSecondCopyWhenFirstIsMissingAndDoesNotBurstAfterStall() {
        assertTrue(sampler.accept(0, true));
        assertFalse(sampler.accept(16_666_666L, true));
        assertTrue(sampler.accept(50_000_000L, true));
        assertFalse(sampler.accept(66_666_666L, true));
        assertTrue(sampler.accept(83_333_333L, true));
        assertTrue(sampler.accept(200_000_000L, true));
        assertFalse(sampler.accept(202_000_000L, true));
        assertTrue(sampler.accept(233_333_333L, true));
    }

    @Test public void keepsNativeThirtyAndResetsOnModeChange() {
        for (int i = 0; i < 30; i++) assertTrue(sampler.accept(i * 33_333_333L, true));
        assertTrue(sampler.accept(975_000_000L, false));
        assertTrue(sampler.accept(980_000_000L, true));
        assertFalse(sampler.accept(990_000_000L, true));
    }
}
