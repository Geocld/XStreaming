package com.xstreaming.audiohaptics;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;

final class PcmIngress {
    static final int MAX_NATIVE_CHUNK_BYTES = 64 * 1024;
    static final int OFFER_ACCEPTED = 0;
    static final int OFFER_ACCEPTED_DROPPED_OLDEST = 1;
    static final int OFFER_INVALID_FORMAT = -3;
    static final int OFFER_MISALIGNED = -4;

    private static final ThreadLocal<ByteBuffer> HEAP_STAGING = ThreadLocal.withInitial(
            () -> ByteBuffer.allocateDirect(MAX_NATIVE_CHUNK_BYTES).order(ByteOrder.LITTLE_ENDIAN));

    interface Sink {
        int offer(
                long handle,
                long generation,
                ByteBuffer buffer,
                int offset,
                int length,
                int sampleRate,
                int channels,
                int encoding);
    }

    private PcmIngress() {
    }

    static int offer(
            long handle,
            long generation,
            ByteBuffer source,
            int offsetInBytes,
            int sizeInBytes,
            int sampleRate,
            int channelCount,
            int nativeEncoding,
            Sink sink) {
        int bytesPerSample = bytesPerSample(nativeEncoding);
        if (source == null || sink == null || bytesPerSample == 0
                || sampleRate <= 0 || channelCount <= 0) {
            return OFFER_INVALID_FORMAT;
        }
        long frameBytesLong = (long) bytesPerSample * channelCount;
        if (frameBytesLong <= 0L || frameBytesLong > Integer.MAX_VALUE) {
            return OFFER_INVALID_FORMAT;
        }
        int frameBytes = (int) frameBytesLong;
        if (offsetInBytes < 0 || sizeInBytes <= 0 || sizeInBytes % frameBytes != 0) {
            return OFFER_MISALIGNED;
        }
        long end = (long) offsetInBytes + sizeInBytes;
        if (end > source.limit()) {
            return OFFER_MISALIGNED;
        }

        int maxChunkBytes = maxChunkBytes(sampleRate, frameBytes);
        if (maxChunkBytes <= 0) {
            return OFFER_INVALID_FORMAT;
        }
        int consumed = 0;
        boolean droppedOldest = false;
        while (consumed < sizeInBytes) {
            int chunkBytes = Math.min(maxChunkBytes, sizeInBytes - consumed);
            int chunkOffset = offsetInBytes + consumed;
            int result;
            if (source.isDirect()) {
                result = sink.offer(
                        handle,
                        generation,
                        source,
                        chunkOffset,
                        chunkBytes,
                        sampleRate,
                        channelCount,
                        nativeEncoding);
            } else {
                ByteBuffer staging = HEAP_STAGING.get();
                staging.clear();
                ByteBuffer copy = source.duplicate();
                copy.position(chunkOffset);
                copy.limit(chunkOffset + chunkBytes);
                staging.put(copy);
                staging.flip();
                result = sink.offer(
                        handle,
                        generation,
                        staging,
                        0,
                        chunkBytes,
                        sampleRate,
                        channelCount,
                        nativeEncoding);
            }
            if (result < OFFER_ACCEPTED) {
                return result;
            }
            droppedOldest |= result == OFFER_ACCEPTED_DROPPED_OLDEST;
            consumed += chunkBytes;
        }
        return droppedOldest ? OFFER_ACCEPTED_DROPPED_OLDEST : OFFER_ACCEPTED;
    }

    private static int maxChunkBytes(int sampleRate, int frameBytes) {
        long maxDurationFrames = Math.max(1L, sampleRate / 10L);
        long durationBound = maxDurationFrames * frameBytes;
        long byteBound = Math.min(MAX_NATIVE_CHUNK_BYTES, durationBound);
        return (int) (byteBound - byteBound % frameBytes);
    }

    private static int bytesPerSample(int nativeEncoding) {
        if (nativeEncoding == 1) {
            return 2;
        }
        if (nativeEncoding == 2) {
            return 4;
        }
        return 0;
    }
}
