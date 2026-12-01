package com.xstreaming;

final class RumbleMixer {
    private static final int DEFAULT_PULSE_MS = 30;
    private static final int AUDIO_STALE_MS = 50;

    static final class Output {
        final int durationMs;
        final int low;
        final int high;
        final int leftTrigger;
        final int rightTrigger;
        final int intensity;

        Output(
                int durationMs,
                int low,
                int high,
                int leftTrigger,
                int rightTrigger,
                int intensity) {
            this.durationMs = durationMs;
            this.low = low;
            this.high = high;
            this.leftTrigger = leftTrigger;
            this.rightTrigger = rightTrigger;
            this.intensity = intensity;
        }

        boolean isZero() {
            return low == 0 && high == 0 && leftTrigger == 0 && rightTrigger == 0;
        }
    }

    private final Source host = new Source();
    private final Source audio = new Source();

    Output updateHost(
            long nowMs,
            int durationMs,
            int low,
            int high,
            int leftTrigger,
            int rightTrigger,
            int intensity) {
        prune(nowMs);
        if (isZero(low, high, leftTrigger, rightTrigger)) {
            host.clear();
        } else {
            int pulseMs = durationMs > 0 ? durationMs : DEFAULT_PULSE_MS;
            host.set(
                    low,
                    high,
                    leftTrigger,
                    rightTrigger,
                    intensity,
                    addSaturated(nowMs, pulseMs));
        }
        return merge(nowMs);
    }

    Output updateAudio(long nowMs, int low, int high, int intensity) {
        prune(nowMs);
        if (isZero(low, high, 0, 0)) {
            audio.clear();
        } else {
            audio.set(
                    low,
                    high,
                    0,
                    0,
                    intensity,
                    addSaturated(nowMs, AUDIO_STALE_MS));
        }
        return merge(nowMs);
    }

    Output clearAudio(long nowMs) {
        audio.clear();
        prune(nowMs);
        return merge(nowMs);
    }

    private Output merge(long nowMs) {
        prune(nowMs);
        if (!host.active && !audio.active) {
            return new Output(0, 0, 0, 0, 0, 3);
        }
        int durationMs;
        int intensity;
        if (audio.active) {
            durationMs = DEFAULT_PULSE_MS;
            intensity = audio.intensity;
        } else {
            durationMs = remainingDuration(nowMs, host.expiresAtMs);
            intensity = host.intensity;
        }
        return new Output(
                durationMs,
                Math.max(host.low, audio.low),
                Math.max(host.high, audio.high),
                host.leftTrigger,
                host.rightTrigger,
                intensity);
    }

    private void prune(long nowMs) {
        if (host.active && nowMs >= host.expiresAtMs) {
            host.clear();
        }
        if (audio.active && nowMs >= audio.expiresAtMs) {
            audio.clear();
        }
    }

    private static int remainingDuration(long nowMs, long expiresAtMs) {
        long remaining = Math.max(1L, expiresAtMs - nowMs);
        return remaining > Integer.MAX_VALUE ? Integer.MAX_VALUE : (int) remaining;
    }

    private static long addSaturated(long left, int right) {
        if (Long.MAX_VALUE - left < right) {
            return Long.MAX_VALUE;
        }
        return left + right;
    }

    private static boolean isZero(int low, int high, int leftTrigger, int rightTrigger) {
        return low == 0 && high == 0 && leftTrigger == 0 && rightTrigger == 0;
    }

    private static final class Source {
        boolean active;
        int low;
        int high;
        int leftTrigger;
        int rightTrigger;
        int intensity = 3;
        long expiresAtMs;

        void set(
                int low,
                int high,
                int leftTrigger,
                int rightTrigger,
                int intensity,
                long expiresAtMs) {
            active = true;
            this.low = low;
            this.high = high;
            this.leftTrigger = leftTrigger;
            this.rightTrigger = rightTrigger;
            this.intensity = intensity;
            this.expiresAtMs = expiresAtMs;
        }

        void clear() {
            active = false;
            low = 0;
            high = 0;
            leftTrigger = 0;
            rightTrigger = 0;
            expiresAtMs = 0L;
        }
    }
}
