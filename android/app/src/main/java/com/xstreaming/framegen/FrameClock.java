package com.xstreaming.framegen;

/** GL-thread clock. Video timestamps have an arbitrary epoch, EGL uses local time. */
public final class FrameClock {
    private long lastSource, lastDraw, mediaTime;
    private boolean usingSource;

    public long sample(long sourceNs, long drawNs) {
        long delta = sourceNs - lastSource;
        usingSource = sourceNs > 0 && lastSource > 0 && delta > 0 && delta < 1_000_000_000L;
        if (lastDraw == 0) {
            mediaTime = drawNs;
        } else if (usingSource) {
            mediaTime += delta;
        } else {
            // A reset or a backwards jump breaks continuity. Missing or constant
            // timestamps on legacy decoders can still use the GL clock.
            long elapsed = Math.max(1, drawNs - lastDraw);
            boolean reset = sourceNs > 0 && lastSource > 0 && delta != 0;
            mediaTime += reset ? Math.max(100_000_000L, elapsed) : elapsed;
        }
        lastSource = sourceNs;
        lastDraw = drawNs;
        return mediaTime;
    }

    public boolean usingSource() { return usingSource; }
}
