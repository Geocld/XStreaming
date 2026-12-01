package com.xstreaming.audiohaptics;

import android.media.AudioFormat;
import android.util.Log;

import java.nio.ByteBuffer;
import java.util.concurrent.atomic.AtomicReference;

/** Lock-free Java ingress for the native-renderer audio haptics worker. */
public final class AudioHapticsBridge {
    private static final String TAG = "AudioHapticsBridge";
    private static final int NATIVE_PCM_I16_LE = 1;
    private static final int NATIVE_PCM_F32_LE = 2;
    private static final int OFFER_STOPPED = -1;
    private static final Object LIFECYCLE_LOCK = new Object();
    private static final AtomicReference<Session> ACTIVE_SESSION = new AtomicReference<>();
    private static final PcmIngress.Sink NATIVE_SINK = AudioHapticsBridge::nativeOfferDirectPcm;

    private static volatile boolean nativeLoadAttempted;
    private static volatile boolean nativeAvailable;

    private AudioHapticsBridge() {
    }

    private static final class Session {
        final long handle;
        final long generation;

        Session(long handle, long generation) {
            this.handle = handle;
            this.generation = generation;
        }
    }

    /** Disabled fast path: one atomic read, without loading JNI or copying PCM. */
    public static boolean isAcceptingPcm() {
        return ACTIVE_SESSION.get() != null;
    }

    public static boolean startNativeSession(long generation, int legacyThreshold) {
        if (generation < 0L) {
            return false;
        }
        synchronized (LIFECYCLE_LOCK) {
            stopNativeSessionLocked();
            if (!ensureNativeLoadedLocked()) {
                return false;
            }
            try {
                long handle = nativeCreate(generation, legacyThreshold);
                if (handle == 0L) {
                    return false;
                }
                ACTIVE_SESSION.set(new Session(handle, generation));
                return true;
            } catch (Throwable error) {
                Log.w(TAG, "Unable to start native audio haptics", error);
                return false;
            }
        }
    }

    public static void configureNativeSession(long generation, int legacyThreshold) {
        if (generation < 0L) {
            return;
        }
        synchronized (LIFECYCLE_LOCK) {
            Session session = ACTIVE_SESSION.get();
            if (session == null) {
                return;
            }
            try {
                nativeConfigure(session.handle, generation, legacyThreshold);
                ACTIVE_SESSION.compareAndSet(session, new Session(session.handle, generation));
            } catch (Throwable error) {
                failClosedLocked(session, "Unable to configure native audio haptics", error);
            }
        }
    }

    public static void resetNativeSession(long generation) {
        if (generation < 0L) {
            return;
        }
        synchronized (LIFECYCLE_LOCK) {
            Session session = ACTIVE_SESSION.get();
            if (session == null) {
                return;
            }
            try {
                nativeReset(session.handle, generation);
                ACTIVE_SESSION.compareAndSet(session, new Session(session.handle, generation));
            } catch (Throwable error) {
                failClosedLocked(session, "Unable to reset native audio haptics", error);
            }
        }
    }

    public static long pollNativeOutput() {
        Session session = ACTIVE_SESSION.get();
        if (session == null) {
            return 0L;
        }
        try {
            return nativePoll(session.handle, session.generation);
        } catch (Throwable error) {
            return 0L;
        }
    }

    public static void stopNativeSession() {
        synchronized (LIFECYCLE_LOCK) {
            stopNativeSessionLocked();
        }
    }

    /**
     * Submits the requested logical buffer range in frame-aligned native queue chunks.
     * The source position and limit are never changed.
     */
    public static int offerPcm(
            ByteBuffer source,
            int offsetInBytes,
            int sizeInBytes,
            int sampleRate,
            int channelCount,
            int androidEncoding) {
        Session session = ACTIVE_SESSION.get();
        if (session == null) {
            return OFFER_STOPPED;
        }
        int nativeEncoding = toNativeEncoding(androidEncoding);
        return PcmIngress.offer(
                session.handle,
                session.generation,
                source,
                offsetInBytes,
                sizeInBytes,
                sampleRate,
                channelCount,
                nativeEncoding,
                NATIVE_SINK);
    }

    private static int toNativeEncoding(int androidEncoding) {
        if (androidEncoding == AudioFormat.ENCODING_PCM_16BIT) {
            return NATIVE_PCM_I16_LE;
        }
        if (androidEncoding == AudioFormat.ENCODING_PCM_FLOAT) {
            return NATIVE_PCM_F32_LE;
        }
        return 0;
    }

    private static boolean ensureNativeLoadedLocked() {
        if (!nativeLoadAttempted) {
            nativeLoadAttempted = true;
            try {
                System.loadLibrary("nano_rs");
                nativeAvailable = true;
            } catch (Throwable error) {
                nativeAvailable = false;
                Log.w(TAG, "nano_rs native library is unavailable", error);
            }
        }
        return nativeAvailable;
    }

    private static void stopNativeSessionLocked() {
        Session session = ACTIVE_SESSION.getAndSet(null);
        if (session == null) {
            return;
        }
        try {
            nativeDestroy(session.handle);
        } catch (Throwable error) {
            Log.w(TAG, "Unable to stop native audio haptics", error);
        }
    }

    private static void failClosedLocked(Session session, String message, Throwable error) {
        if (ACTIVE_SESSION.compareAndSet(session, null)) {
            try {
                nativeDestroy(session.handle);
            } catch (Throwable ignored) {
            }
        }
        Log.w(TAG, message, error);
    }

    private static native long nativeCreate(long generation, int legacyThreshold);

    private static native void nativeConfigure(long handle, long generation, int legacyThreshold);

    private static native int nativeOfferDirectPcm(
            long handle,
            long generation,
            ByteBuffer buffer,
            int offset,
            int length,
            int sampleRate,
            int channels,
            int encoding);

    private static native long nativePoll(long handle, long generation);

    private static native void nativeReset(long handle, long generation);

    private static native void nativeDestroy(long handle);
}
