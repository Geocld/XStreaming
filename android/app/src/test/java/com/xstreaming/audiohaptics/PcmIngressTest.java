package com.xstreaming.audiohaptics;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

import java.io.ByteArrayOutputStream;
import java.nio.ByteBuffer;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

public class PcmIngressTest {
    private static final class CapturingSink implements PcmIngress.Sink {
        final ByteArrayOutputStream bytes = new ByteArrayOutputStream();
        final List<Integer> offsets = new ArrayList<>();
        final List<Integer> lengths = new ArrayList<>();
        int sampleRate;
        int channels;
        int encoding;
        boolean allDirect = true;

        @Override
        public int offer(
                long handle,
                long generation,
                ByteBuffer buffer,
                int offset,
                int length,
                int sampleRate,
                int channels,
                int encoding) {
            assertEquals(41L, handle);
            assertEquals(7L, generation);
            this.sampleRate = sampleRate;
            this.channels = channels;
            this.encoding = encoding;
            allDirect &= buffer.isDirect();
            offsets.add(offset);
            lengths.add(length);
            ByteBuffer view = buffer.duplicate();
            view.position(offset);
            view.limit(offset + length);
            byte[] chunk = new byte[length];
            view.get(chunk);
            bytes.write(chunk, 0, chunk.length);
            return PcmIngress.OFFER_ACCEPTED;
        }
    }

    @Test
    public void directBufferPreservesRangeMetadataAndSourceState() {
        ByteBuffer source = ByteBuffer.allocateDirect(7_008);
        byte[] expected = sequence(7_000);
        source.position(4);
        source.put(expected);
        source.position(2);
        source.limit(7_004);

        CapturingSink sink = new CapturingSink();
        int result = PcmIngress.offer(41L, 7L, source, 4, 7_000, 8_000, 2, 1, sink);

        assertEquals(PcmIngress.OFFER_ACCEPTED, result);
        assertEquals(2, source.position());
        assertEquals(7_004, source.limit());
        assertEquals(Arrays.asList(4, 3_204, 6_404), sink.offsets);
        assertEquals(Arrays.asList(3_200, 3_200, 600), sink.lengths);
        assertArrayEquals(expected, sink.bytes.toByteArray());
        assertEquals(8_000, sink.sampleRate);
        assertEquals(2, sink.channels);
        assertEquals(1, sink.encoding);
    }

    @Test
    public void heapBufferUsesDirectStagingAndMaintainsByteOrder() {
        byte[] sourceBytes = new byte[50_008];
        byte[] expected = sequence(50_000);
        System.arraycopy(expected, 0, sourceBytes, 8, expected.length);
        ByteBuffer source = ByteBuffer.wrap(sourceBytes);
        source.position(3);
        source.limit(sourceBytes.length);

        CapturingSink sink = new CapturingSink();
        int result = PcmIngress.offer(41L, 7L, source, 8, 50_000, 48_000, 2, 1, sink);

        assertEquals(PcmIngress.OFFER_ACCEPTED, result);
        assertEquals(3, source.position());
        assertEquals(sourceBytes.length, source.limit());
        assertEquals(Arrays.asList(0, 0, 0), sink.offsets);
        assertEquals(Arrays.asList(19_200, 19_200, 11_600), sink.lengths);
        assertArrayEquals(expected, sink.bytes.toByteArray());
        assertTrue(sink.allDirect);
        assertEquals(48_000, sink.sampleRate);
        assertEquals(2, sink.channels);
        assertEquals(1, sink.encoding);
    }

    @Test
    public void malformedRangesAreRejectedBeforeCallingSink() {
        ByteBuffer source = ByteBuffer.allocateDirect(64);
        CapturingSink sink = new CapturingSink();
        assertEquals(
                PcmIngress.OFFER_MISALIGNED,
                PcmIngress.offer(41L, 7L, source, -1, 8, 48_000, 2, 1, sink));
        assertEquals(
                PcmIngress.OFFER_MISALIGNED,
                PcmIngress.offer(41L, 7L, source, 0, 7, 48_000, 2, 1, sink));
        assertEquals(
                PcmIngress.OFFER_MISALIGNED,
                PcmIngress.offer(41L, 7L, source, 60, 8, 48_000, 2, 1, sink));
        assertEquals(
                PcmIngress.OFFER_INVALID_FORMAT,
                PcmIngress.offer(41L, 7L, source, 0, 8, 48_000, 2, 99, sink));
        assertEquals(0, sink.lengths.size());
    }

    private static byte[] sequence(int length) {
        byte[] bytes = new byte[length];
        for (int index = 0; index < length; index++) {
            bytes[index] = (byte) (index * 31 + 7);
        }
        return bytes;
    }
}
