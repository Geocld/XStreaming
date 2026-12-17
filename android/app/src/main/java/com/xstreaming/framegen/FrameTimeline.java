package com.xstreaming.framegen;

import java.util.ArrayDeque;

/** Match accepted GL samples to ImageReader buffers without holding a lock across eglSwapBuffers. */
public final class FrameTimeline {
    public static final class Sample {
        private final long eglNs;
        public final long timestampNs;
        public final long intervalNs;
        public final long sequence;

        private Sample(long eglNs, long timestampNs, long intervalNs, long sequence) {
            this.eglNs = eglNs;
            this.timestampNs = timestampNs;
            this.intervalNs = intervalNs;
            this.sequence = sequence;
        }
    }

    private final ArrayDeque<Sample> pending = new ArrayDeque<>();
    private final int capacity;
    private long sequence;
    private boolean matchedTimestamp;

    public FrameTimeline(int capacity) {
        this.capacity = capacity;
    }

    // Only after intentional duplicate filtering. Even a failed export consumes a number.
    public void submit(long timestampUs, int fps) {
        submit(timestampUs, fps, timestampUs * 1000L);
    }

    public synchronized void submit(long timestampUs, int fps, long mediaNs) {
        if (pending.size() == capacity) pending.removeFirst();
        long intervalNs = (1_000_000_000L + fps / 2) / fps;
        pending.addLast(new Sample(timestampUs * 1000L, mediaNs, intervalNs, ++sequence));
    }

    public synchronized Sample acquire(long timestampNs) {
        Sample first = pending.peekFirst();
        if (first == null) return null;
        if (first.eglNs == timestampNs) {
            matchedTimestamp = true;
            return pending.removeFirst();
        }
        for (Sample sample : pending) {
            if (sample.eglNs != timestampNs) continue;
            matchedTimestamp = true;
            while (pending.peekFirst() != sample) pending.removeFirst();
            return pending.removeFirst();
        }
        // Some EGL implementations replace presentation timestamps. Keep FIFO
        // order on those devices, still accounting for each discarded image.
        // Once timestamps match, a stale buffer must not steal newer metadata.
        return matchedTimestamp ? null : pending.removeFirst();
    }
}
