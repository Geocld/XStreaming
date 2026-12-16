package com.xstreaming.framegen;

/** Select one GL draw per game tick without assuming every duplicate arrived. */
public final class FrameSampler {
    private static final long PERIOD = 1_000_000_000L / 30;
    private static final long TOLERANCE = PERIOD / 4;
    private long nextNs;
    private boolean started;

    public boolean accept(long timeNs, boolean sampleAt30) {
        if (!sampleAt30) {
            started = false;
            return true;
        }
        // Allow half a 60 Hz tick of jitter. Re-anchor after a missing
        // tick rather than catching up with two nearly simultaneous frames.
        if (!started || timeNs > nextNs + TOLERANCE || timeNs < nextNs - PERIOD * 2) {
            started = true;
            nextNs = timeNs;
        }
        if (timeNs < nextNs - TOLERANCE) return false;
        nextNs += PERIOD;
        return true;
    }
}
