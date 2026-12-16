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

    // A 4x context already has a shader pass at t=0.5. Keep it around
    // across VRR changes and 30/60 FPS transitions instead of blanking the view.
    public static int capacity(int requested, int selected, float refreshHz) {
        if (requested == 0 && selected != 3 && select(0, 30, refreshHz) == 4) return 4;
        return Math.max(2, selected);
    }

    public static boolean canReuse(int capacity, int selected) {
        return selected == 1 || selected == capacity || (capacity == 4 && selected == 2);
    }

    public static int select(int requested, int inputFps, float refreshHz) {
        if (requested >= 2 && requested <= 4) {
            return requested;
        }
        // Android reports fractional timings such as 59.94 and 119.88 Hz.
        int hz = refreshHz > 1 && Float.isFinite(refreshHz) ? Math.round(refreshHz) : 60;
        int fps = inputFps == 30 ? 30 : 60;
        return Math.max(1, Math.min(4, hz / fps));
    }
}
