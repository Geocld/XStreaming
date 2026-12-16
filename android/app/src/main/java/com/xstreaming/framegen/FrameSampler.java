package com.xstreaming.framegen;

/** Preserve the phase of a duplicated stream across GL scheduling jitter. */
public final class FrameSampler {
    private static final long PERIOD = 1_000_000_000L / 30;
    private long lastKeptNs;
    private boolean started;
    private boolean skippedCopy;

    public boolean accept(long timeNs, boolean sampleAt30) {
        if (!sampleAt30) {
            started = false;
            return true;
        }
        long elapsed = timeNs - lastKeptNs;
        if (started && elapsed >= 0) {
            // Prefer alternating draws as in the original 2x path. At 120 Hz
            // a duplicate can arrive after 25 ms, followed by a fresh draw
            // just 8 ms later. A deadline alone can select A,A,C instead of A,B,C.
            // Accept the next draw directly if nearly a full game tick passed
            // (missing copy or native 30 Hz). Ignore very short catch-up bursts.
            long minimum = skippedCopy ? PERIOD / 2 : PERIOD * 7 / 8;
            if (elapsed < minimum) {
                skippedCopy = true;
                return false;
            }
        }
        started = true;
        skippedCopy = false;
        lastKeptNs = timeNs;
        return true;
    }
}
