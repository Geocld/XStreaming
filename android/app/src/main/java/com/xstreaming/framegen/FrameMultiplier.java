package com.xstreaming.framegen;

/** 0 requests automatic selection. 1 is the runtime's pass-through mode. */
public final class FrameMultiplier {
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

    // At 30 x 3 a 120 Hz panel repeats every third frame. Prefer a mode
    // with equal presentation intervals, but keep auto targeting 120 Hz.
    public static float preferredRateFor(int multiplier, int fps, float... rates) {
        if (multiplier == 3 && fps == 30) {
            float aligned = 0;
            for (float rate : rates) {
                if (Float.isFinite(rate) && rate > 1 && Math.round(rate) % 90 == 0) {
                    aligned = Math.max(aligned, rate);
                }
            }
            if (aligned > 0) return aligned;
        }
        return preferredRate(rates);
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

    // A 4x session can switch to the midpoint without rebuilding. During
    // a brief dip, only use a subset that fits the current display. Leave
    // 3x to the stable-rate filter: it has no t=0.5 output to reuse.
    public static int transientLimit(int capacity, int selected, int fps, float hz) {
        if (capacity != 4 || selected != 4) return selected;
        int available = select(4, fps, hz);
        return available < 4 ? Math.min(2, available) : 4;
    }

    public static int select(int requested, int inputFps, float refreshHz) {
        // The preference is a ceiling. Android can drop to 60 Hz mid-session.
        int ceiling = requested >= 2 && requested <= 4 ? requested : 4;
        // Android reports fractional timings such as 59.94 and 119.88 Hz.
        int hz = refreshHz > 1 && Float.isFinite(refreshHz) ? Math.round(refreshHz) : 60;
        int fps = inputFps == 30 ? 30 : 60;
        return Math.max(1, Math.min(ceiling, hz / fps));
    }
}
