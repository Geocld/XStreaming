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
        // A 165 Hz panel can use more of a 60 → 180 stream than a 120 Hz mode.
        // Native pacing distributes the fractional part over successive pairs.
        return sufficient > 0 ? sufficient : fastest;
    }

    // Auto may switch between 30 FPS gameplay and a 60 FPS menu. Allocate
    // enough slots for both at the chosen refresh rate to avoid a blank restart.
    public static int capacity(int requested, int selected, float refreshHz) {
        int ceiling = requested == 0 ? select(0, 30, refreshHz) : requested;
        return Math.max(Math.max(2, selected), Math.min(4, ceiling));
    }

    // Both 3.1 paths and 4.0 select the exact interpolation times at submission.
    public static boolean canReuse(int capacity, int selected) {
        return selected >= 1 && selected <= capacity;
    }

    // The factor is a ceiling. The presenter needs the panel period in both modes.
    public static long pacingPeriodNs(float hz) {
        return Float.isFinite(hz) && hz > 1 ? (long) (1_000_000_000d / hz) : 0;
    }

    public static int select(int requested, int inputFps, float refreshHz) {
        // Keep a manual request unchanged across display mode switches.
        if (requested >= 2 && requested <= 4) return requested;
        // Android reports fractional timings such as 59.94 and 119.88 Hz.
        int hz = refreshHz > 1 && Float.isFinite(refreshHz) ? Math.round(refreshHz) : 60;
        int fps = inputFps == 30 ? 30 : 60;
        // A fractional ratio needs both adjacent factors (e.g. 2x and 3x at 165/60).
        return Math.max(1, Math.min(4, (int) Math.ceil((double) hz / fps)));
    }
}
