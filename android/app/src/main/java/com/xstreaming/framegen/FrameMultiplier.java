package com.xstreaming.framegen;

/** 0 requests automatic selection. 1 is the runtime's pass-through mode. */
public final class FrameMultiplier {
    public static final int DEFAULT_MULTIPLIER = 2;

    private FrameMultiplier() {}

    // Prefer a mode that can present a 120 FPS stream evenly. Faster panels
    // without a matching mode still benefit from the highest available rate.
    public static float preferredRate(float... rates) {
        float fastest = 0, aligned = 0;
        for (float rate : rates) {
            if (!Float.isFinite(rate) || rate < 1) continue;
            fastest = Math.max(fastest, rate);
            if (Math.round(rate) % 120 == 0) aligned = Math.max(aligned, rate);
        }
        return aligned > 0 ? aligned : fastest;
    }

    // Request the content rate, not the fastest panel mode. Auto targets 120 Hz.
    public static int targetRate(int requested, int inputFps) {
        if (requested < 2 || requested > 4) return 120;
        return (inputFps == 30 ? 30 : 60) * requested;
    }

    public static float preferredRateFor(int multiplier, int fps, float... rates) {
        int target = targetRate(multiplier, fps);
        float aligned = 0, sufficient = 0, fastest = 0;
        for (float rate : rates) {
            if (!Float.isFinite(rate) || rate < 1) continue;
            fastest = Math.max(fastest, rate);
            if (Math.round(rate) < target) continue;
            if (sufficient == 0 || rate < sufficient) sufficient = rate;
            if (Math.round(rate) % target == 0 && (aligned == 0 || rate < aligned)) aligned = rate;
        }
        if (aligned > 0) return aligned;
        if (sufficient > 0) return sufficient;
        // Fall back to the largest whole number of input frames per cycle.
        int input = fps == 30 ? 30 : 60;
        float fallback = 0;
        for (float rate : rates) {
            if (Float.isFinite(rate) && Math.round(rate) % input == 0) fallback = Math.max(fallback, rate);
        }
        return fallback >= input * 2 - 0.5f ? fallback : fastest;
    }

    // A 4x context already has a shader pass at t=0.5. Keep it around
    // across VRR changes and 30/60 FPS transitions instead of blanking the view.
    public static int capacity(int requested, int selected, float refreshHz) {
        if ((requested == 0 || requested == 4) && selected != 3
                && select(0, 30, refreshHz) == 4) return 4;
        return Math.max(2, selected);
    }

    public static boolean canReuse(int capacity, int selected) {
        return selected == 1 || selected == capacity || (capacity == 4 && selected == 2);
    }

    // Zero lets the native presenter use the media clock alone. For a manual
    // factor the display compositor, not LSFG, decides which posts can scan out.
    public static long pacingPeriodNs(int requested, float hz) {
        if (requested >= 2 && requested <= 4) return 0;
        return Float.isFinite(hz) && hz > 1 ? (long) (1_000_000_000d / hz) : 0;
    }

    public static int select(int requested, int inputFps, float refreshHz) {
        // A manual factor defines interpolation positions. The compositor can
        // omit positions when the display slows down without rebuilding LSFG.
        if (requested >= 2 && requested <= 4) return requested;
        // Android reports fractional timings such as 59.94 and 119.88 Hz.
        int hz = refreshHz > 1 && Float.isFinite(refreshHz) ? Math.round(refreshHz) : 60;
        int fps = inputFps == 30 ? 30 : 60;
        return Math.max(1, Math.min(4, hz / fps));
    }
}
