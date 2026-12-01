package com.xstreaming.audiohaptics;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/** Deterministic PCM used only by the Debug-screen audio-haptics demo. */
final class AudioHapticsDemoPcm {
    static final int SAMPLE_RATE = 48_000;
    static final int CHANNELS = 2;
    static final int FRAMES_PER_TICK = SAMPLE_RATE / 100;
    static final int BYTES_PER_TICK = FRAMES_PER_TICK * CHANNELS * 2;
    static final int DURATION_TICKS = 700;

    private AudioHapticsDemoPcm() {
    }

    static ByteBuffer allocateBuffer() {
        return ByteBuffer.allocateDirect(BYTES_PER_TICK).order(ByteOrder.LITTLE_ENDIAN);
    }

    static void fillTick(ByteBuffer target, int tick) {
        if (target == null || target.capacity() < BYTES_PER_TICK || tick < 0) {
            throw new IllegalArgumentException("Invalid audio haptics demo buffer or tick");
        }
        target.clear();
        target.order(ByteOrder.LITTLE_ENDIAN);
        for (int frame = 0; frame < FRAMES_PER_TICK; frame++) {
            long sampleIndex = (long) tick * FRAMES_PER_TICK + frame;
            double time = sampleIndex / (double) SAMPLE_RATE;
            double left = 0.0;
            double right = 0.0;

            if (tick < 350) {
                double bgm = 0.12 * Math.sin(2.0 * Math.PI * 220.0 * time)
                        + 0.08 * Math.sin(2.0 * Math.PI * 329.6 * time);
                long kickSample = sampleIndex % (SAMPLE_RATE / 2L);
                double kickTime = kickSample / (double) SAMPLE_RATE;
                double kick = kickTime < 0.12
                        ? 0.20 * Math.exp(-kickTime / 0.04)
                                * Math.sin(2.0 * Math.PI * 60.0 * kickTime)
                        : 0.0;
                left = bgm + kick;
                right = bgm + kick;
                if (tick >= 320 && tick < 324) {
                    double burst = 0.55 * noise(sampleIndex);
                    left += burst;
                    right += burst;
                }
            } else if (tick >= 400 && tick < 450) {
                double bass = Math.sin(2.0 * Math.PI * 100.0 * time);
                left = 0.50 * bass;
                right = 0.18 * bass;
            } else if (tick >= 500 && tick < 550) {
                double treble = Math.sin(2.0 * Math.PI * 3_000.0 * time);
                left = 0.18 * treble;
                right = 0.50 * treble;
            } else if (tick >= 600 && tick < 604) {
                left = 0.65 * noise(sampleIndex);
                right = 0.65 * noise(sampleIndex + 17);
            }

            target.putShort(toPcm16(left));
            target.putShort(toPcm16(right));
        }
        target.flip();
    }

    private static double noise(long sampleIndex) {
        long value = sampleIndex * 1_103_515_245L + 12_345L;
        return (((value >>> 8) & 0xffffL) / 32_767.5) - 1.0;
    }

    private static short toPcm16(double value) {
        double clamped = Math.max(-1.0, Math.min(1.0, value));
        return (short) Math.round(clamped * Short.MAX_VALUE);
    }
}
