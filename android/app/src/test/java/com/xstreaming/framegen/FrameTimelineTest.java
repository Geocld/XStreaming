package com.xstreaming.framegen;

import org.junit.Test;
import static org.junit.Assert.*;

public class FrameTimelineTest {
    private final FrameTimeline timeline = new FrameTimeline(4);

    @Test public void intentionalDuplicatesDoNotCreateGaps() {
        FrameSampler sampler = new FrameSampler();
        for (long us : new long[] {1000, 26000, 34333, 59333, 67667}) {
            if (sampler.accept(us * 1000, true)) timeline.submit(us, 30);
        }
        assertEquals(1, timeline.acquire(1_000_000).sequence);
        assertEquals(2, timeline.acquire(34_333_000).sequence);
        assertEquals(3, timeline.acquire(67_667_000).sequence);
    }

    @Test public void missedExportLeavesAHoleEvenWhenNextDrawCatchesUp() {
        timeline.submit(1000, 30);
        timeline.submit(31000, 30);
        timeline.submit(49000, 30);
        timeline.submit(82000, 30);
        assertEquals(1, timeline.acquire(1_000_000).sequence);
        assertEquals(3, timeline.acquire(49_000_000).sequence);
        assertEquals(4, timeline.acquire(82_000_000).sequence);
    }

    @Test public void trimAndFpsChangePreserveOriginalSampleMetadata() {
        timeline.submit(1000, 30);
        timeline.submit(34333, 30);
        timeline.submit(51000, 60);
        timeline.acquire(1_000_000); // reader discarded the oldest image
        FrameTimeline.Sample sample = timeline.acquire(34_333_000);
        assertEquals(2, sample.sequence);
        assertEquals(33_333_333, sample.intervalNs);
        assertEquals(16_666_667, timeline.acquire(51_000_000).intervalNs);
    }

    @Test public void staleImageCannotStealMetadataFromNextDraw() {
        for (int i = 1; i <= 6; ++i) {
            timeline.submit(i * 33000L, 30);
            if (i == 1) timeline.acquire(33_000_000);
        }
        assertNull(timeline.acquire(66_000_000));
        assertEquals(3, timeline.acquire(99_000_000).sequence);
    }

    @Test public void boundedFallbackForRewrittenEglTimestamps() {
        for (int i = 1; i <= 5; ++i) timeline.submit(i * 33000L, 30);
        assertEquals(2, timeline.acquire(0).sequence);
        assertEquals(99_000_000L, timeline.acquire(0).timestampNs);
    }
}
