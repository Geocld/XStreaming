package com.xstreaming.framegen;

import java.lang.ref.WeakReference;
import java.util.Arrays;

/**
 * Some WebRTC builds replace the timestamp with zero on the way to VideoSink,
 * but forward the same texture buffer. Match by identity, never by decode order:
 * a sink may drop frames or receive a different stream. Do not pin GPU buffers.
 */
public final class DecodedTime {
    private DecodedTime() {}

    private static final WeakReference<?>[] buffers = new WeakReference<?>[8];
    private static final long[] times = new long[buffers.length];
    private static volatile int listeners;
    private static int cursor;

    public static synchronized void attach() { listeners++; }

    public static synchronized void detach() {
        if (--listeners == 0) Arrays.fill(buffers, null);
    }

    public static void record(Object buffer, long timestampNs) {
        if (listeners == 0) return;
        synchronized (DecodedTime.class) {
            if (listeners == 0) return;
            cursor = (cursor + 1) % buffers.length;
            buffers[cursor] = new WeakReference<>(buffer);
            times[cursor] = timestampNs;
        }
    }

    public static long resolve(Object buffer, long timestampNs) {
        if (timestampNs > 0) return timestampNs;
        synchronized (DecodedTime.class) {
            for (int n = 0; n < buffers.length; n++) {
                int index = (cursor + buffers.length - n) % buffers.length;
                WeakReference<?> ref = buffers[index];
                if (ref != null && ref.get() == buffer) return times[index];
            }
        }
        return 0;
    }
}
