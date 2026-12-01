package com.xstreaming.audiohaptics;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

public class AudioHapticsDemoPcmTest {
    @Test
    public void demoStagesAreDeterministicAndChannelDirected() {
        ByteBuffer first = AudioHapticsDemoPcm.allocateBuffer();
        ByteBuffer second = AudioHapticsDemoPcm.allocateBuffer();
        AudioHapticsDemoPcm.fillTick(first, 320);
        AudioHapticsDemoPcm.fillTick(second, 320);
        assertEquals(AudioHapticsDemoPcm.BYTES_PER_TICK, first.remaining());
        assertEquals(first, second);

        assertRms(AudioHapticsDemoPcm.allocateBuffer(), 360, 0.0, 0.0);

        double[] bass = rms(AudioHapticsDemoPcm.allocateBuffer(), 410);
        assertTrue("bass stage should favor left", bass[0] > bass[1] * 2.0);

        double[] treble = rms(AudioHapticsDemoPcm.allocateBuffer(), 510);
        assertTrue("treble stage should favor right", treble[1] > treble[0] * 2.0);

        double[] impact = rms(AudioHapticsDemoPcm.allocateBuffer(), 601);
        assertTrue(impact[0] > 0.1 && impact[1] > 0.1);
    }

    private static void assertRms(
            ByteBuffer buffer,
            int tick,
            double expectedLeft,
            double expectedRight) {
        double[] actual = rms(buffer, tick);
        assertEquals(expectedLeft, actual[0], 0.0);
        assertEquals(expectedRight, actual[1], 0.0);
    }

    private static double[] rms(ByteBuffer buffer, int tick) {
        AudioHapticsDemoPcm.fillTick(buffer, tick);
        ByteBuffer samples = buffer.duplicate().order(ByteOrder.LITTLE_ENDIAN);
        double leftSq = 0.0;
        double rightSq = 0.0;
        int frames = 0;
        while (samples.remaining() >= 4) {
            double left = samples.getShort() / 32768.0;
            double right = samples.getShort() / 32768.0;
            leftSq += left * left;
            rightSq += right * right;
            frames += 1;
        }
        return new double[] {
                Math.sqrt(leftSq / frames),
                Math.sqrt(rightSq / frames)
        };
    }
}
