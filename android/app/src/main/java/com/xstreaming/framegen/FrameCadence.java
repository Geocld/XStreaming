package com.xstreaming.framegen;

import java.nio.ByteBuffer;

/** Estimates the game cadence separately from the rate of the decoded stream. */
public final class FrameCadence {
    private static final int WINDOW = 42;
    private static final int STARTUP_STREAK = 12;
    private final byte[] luma;
    private final byte[] pixels;
    private final int[] votes = new int[WINDOW];
    private long lastTime;
    private double intervalMs;
    private int timingSamples;
    private double lastDelta;
    private int count, cursor, sum, detected;
    private boolean slowStream;
    private int streak, lastDirection;

    FrameCadence(int pixelCount) {
        luma = new byte[pixelCount];
        pixels = new byte[pixelCount * 4];
    }

    public int fps() {
        return slowStream ? 30 : detected;
    }

    public boolean dropAlternate() {
        return !slowStream && detected == 30;
    }

    void reset() {
        lastTime = count = cursor = sum = detected = 0;
        intervalMs = lastDelta = 0;
        timingSamples = 0;
        streak = lastDirection = 0;
        slowStream = false;
    }

    void sample(long timeNs, ByteBuffer rgba) {
        double dt = (timeNs - lastTime) / 1e6;
        if (dt <= 0 || dt > 200) reset();
        rgba.get(pixels);
        int difference = 0;
        for (int i = 0, j = 0; i < luma.length; i++, j += 4) {
            int y = (77 * (pixels[j] & 255) + 150 * (pixels[j + 1] & 255)
                    + 29 * (pixels[j + 2] & 255)) >> 8;
            // Suppress small compression changes and cap single-pixel outliers.
            difference += Math.min(64, Math.max(0, Math.abs(y - (luma[i] & 255)) - 4));
            luma[i] = (byte) y;
        }
        boolean first = lastTime == 0;
        lastTime = timeNs;
        if (first) return;

        if (timingSamples < 12) timingSamples++;
        intervalMs += (Math.min(dt, 50) - intervalMs) / timingSamples;
        // Already arriving at 30 Hz? Never halve this stream a second time.
        boolean slow = timingSamples >= 8 && intervalMs > (slowStream ? 21 : 26);
        if (slow != slowStream) {
            slowStream = slow;
            count = cursor = sum = detected = 0;
            lastDelta = 0;
            streak = lastDirection = 0;
        }
        if (slow) return;

        double delta = (double) difference / luma.length;
        double peak = Math.max(delta, lastDelta);
        double ratio = Math.min(delta, lastDelta) / Math.max(peak, 0.001);
        // During startup, even a small moving region can reveal AABB. Require
        // six uninterrupted pairs with alternating high/low differences so
        // noise, isolated cuts and monotonic changes cannot accumulate votes.
        // Only the normal window below may switch an established cadence.
        if (detected == 0 && count > 0) {
            int direction = Double.compare(delta, lastDelta);
            boolean continuous = dt <= 40 && peak <= 32;
            if (continuous && peak >= 0.015 && ratio < 0.15) {
                streak = streak > 0 && direction != lastDirection ? streak + 1 : 1;
            } else if (continuous && peak >= 0.06 && ratio > 0.55) {
                streak = Math.min(0, streak) - 1;
            } else {
                streak = 0;
            }
            lastDirection = direction;
            if (streak >= STARTUP_STREAK) detected = 30;
            if (streak <= -STARTUP_STREAK) detected = 60;
        }
        lastDelta = delta;
        // AABB gives alternating small and large deltas. Static screens and
        // isolated scene cuts do not provide enough evidence to change modes.
        int vote = peak < 0.06 || peak > 32 ? 0 : ratio < 0.24 ? 1 : ratio > 0.38 ? -1 : 0;
        if (count == WINDOW) sum -= votes[cursor];
        else count++;
        votes[cursor] = vote;
        cursor = (cursor + 1) % WINDOW;
        sum += vote;
        if (count >= 24) {
            int threshold = detected == 0 ? 16 : 23;
            if (sum >= threshold) detected = 30;
            if (sum <= -threshold) detected = 60;
        }
    }
}
