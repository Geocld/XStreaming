package com.xstreaming.framegen;

/** Runs on the display monitor. Only evaluate complete, distinct GPU windows. */
public final class FrameLoad {
    private int limit = 4;
    private int slowWindows;
    private int healthyWindows;
    private int input;
    private String overload;
    private String reason;
    private float stableHz;
    private int candidateHz, ticks;

    public String reason() {
        return reason;
    }

    public boolean overBudget(double workMs, double queueMs) {
        return input > 0 && (workMs > 1000.0 / input || queueMs > (1000.0 / input) * 0.55);
    }

    // Some panels briefly change mode during touch gestures. Rebuilding a
    // 3x context on every such change interrupts the stream. The overload
    // detector operates independently and never waits for this filter.
    public float refresh(float hz) {
        int rounded = Math.round(hz);
        if (candidateHz != rounded) {
            ticks = 0;
            candidateHz = rounded;
        }
        if (stableHz == 0 || ++ticks >= (hz < stableHz ? 6 : 3)) {
            stableHz = hz;
            ticks = 0;
        }
        return stableHz;
    }

    private long retryMs;
    private long cooldownMs = 15_000;

    public void reset() {
        limit = 4;
        overload = reason = null;
        slowWindows = healthyWindows = 0;
        cooldownMs = 15_000;
    }

    public int select(int requested, int fps, float hz) {
        if (input != fps) {
            reset();
            input = fps;
        }
        int target = FrameMultiplier.select(requested, fps, hz);
        reason = limit < target ? overload : target == 1 && requested == 0 ? "refresh" : null;
        return Math.min(limit, target);
    }

    public void observe(int current, double workMs, double queueMs, long nowMs) {
        if (current <= 1 || input <= 0 || workMs <= 0) return;
        double budget = 1000.0 / input;
        boolean slow = overBudget(workMs, queueMs);
        slowWindows = slow ? slowWindows + 1 : 0;
        if (slowWindows >= 2 || workMs > budget * 1.10 || queueMs > budget) {
            // A 4x allocation can run its midpoint alone. 3x needs a rebuild.
            overload = workMs > budget ? "processing" : "queue";
            limit = current > 2 ? 2 : 1;
            retryMs = nowMs + cooldownMs;
            cooldownMs = Math.min(120_000, cooldownMs * 2);
            slowWindows = healthyWindows = 0;
        } else if (current == limit && limit < 4) {
            boolean headroom = workMs < budget * 0.65 && queueMs < budget * 0.1;
            healthyWindows = headroom ? healthyWindows + 1 : 0;
            if (healthyWindows >= 3 && nowMs >= retryMs) {
                limit = 4;
                healthyWindows = 0;
            }
        }
    }

    // Pass-through produces no GPU windows. Probe 2x again after a cooldown.
    public void tick(long nowMs) {
        if (limit == 1 && nowMs >= retryMs) limit = 2;
    }
}
