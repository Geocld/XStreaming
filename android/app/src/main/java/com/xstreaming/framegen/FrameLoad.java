package com.xstreaming.framegen;

/** Runs on the display monitor. Only evaluate complete, distinct GPU windows. */
public final class FrameLoad {
    public static final int WINDOW_SIZE = 11;
    private long lastSerial;
    private boolean focused = true, discardPartial;
    private String overlayLimit;
    private int missedWindows;
    private boolean lastOverBudget;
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
        lastOverBudget = false;
        overlayLimit = overload = reason = null;
        missedWindows = slowWindows = healthyWindows = 0;
        cooldownMs = 15_000;
    }

    // A modal window can add GPU work for its entire lifetime. Keep protecting
    // the queue, without charging that overload to gameplay's retry timer.
    public void setFocused(boolean value) {
        if (focused == value) return;
        focused = value;
        overlayLimit = null;
        discardPartial = value;
        missedWindows = slowWindows = healthyWindows = 0;
    }

    // Extended native sample: total work, count, serial, queue time, late
    // history-only pairs, multiplier and input period start at index 4.
    public boolean observeWindow(int current, long[] window, long nowMs) {
        if (window[6] <= lastSerial || window[5] <= 0 || input <= 0) return false;
        lastSerial = window[6];
        if (window[9] != current || window[10] != (1_000_000_000L + input / 2) / input) {
            missedWindows = slowWindows = healthyWindows = 0;
            return false;
        }
        if (discardPartial) {
            discardPartial = false;
            return false;
        }
        double workMs = window[4] / (1e6 * window[5]);
        double queueMs = window[7] / (1e6 * window[5]);
        if (!focused) {
            observe(current, workMs, queueMs, nowMs);
            return false;
        }
        // Skipped predictions make the mean look healthy. Warn only after
        // two windows missing >=20% of 2x predictions. Input gaps don't count.
        missedWindows = current == 2 && window[8] * 5 >= window[5] ? missedWindows + 1 : 0;
        observe(current, workMs, queueMs, nowMs);
        lastOverBudget = overBudget(workMs, queueMs) || missedWindows >= 2;
        return true;
    }

    public boolean lastOverBudget() {
        return lastOverBudget;
    }

    public int select(int requested, int fps, float hz) {
        if (input != fps) {
            reset();
            input = fps;
        }
        int target = FrameMultiplier.select(requested, fps, hz);
        if (overlayLimit != null && target > 1 && limit > 1) {
            reason = overlayLimit;
            return 1;
        }
        reason = limit < target ? overload : target == 1 && requested == 0 ? "refresh" : null;
        if (reason == null && target == 2 && missedWindows >= 2) reason = "skipping";
        return Math.min(limit, target);
    }

    public void observe(int current, double workMs, double queueMs, long nowMs) {
        if (current <= 1 || input <= 0 || workMs <= 0) return;
        double budget = 1000.0 / input;
        boolean slow = overBudget(workMs, queueMs);
        slowWindows = slow ? slowWindows + 1 : 0;
        if (slowWindows >= 2 || workMs > budget * 1.10 || queueMs > budget) {
            // A 4x allocation can run its midpoint alone. 3x needs a rebuild.
            String cause = workMs > budget ? "processing" : "queue";
            if (!focused) {
                overlayLimit = cause;
                return;
            }
            overload = cause;
            limit = current > 2 ? 2 : 1;
            retryMs = nowMs + cooldownMs;
            cooldownMs = Math.min(120_000, cooldownMs * 2);
            missedWindows = slowWindows = healthyWindows = 0;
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
