package com.xstreaming.framegen;

/** 0 requests automatic selection. 1 is the runtime's pass-through mode. */
public final class FrameMultiplier {
    private FrameMultiplier() {}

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
