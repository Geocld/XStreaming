package com.xstreaming.audiohaptics;

import android.media.AudioFormat;
import android.util.Log;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;

import com.facebook.react.bridge.ReactApplicationContext;
import com.facebook.react.bridge.ReactContextBaseJavaModule;
import com.facebook.react.bridge.ReactMethod;
import com.xstreaming.GamepadManager;

import java.nio.ByteBuffer;

public final class AudioHapticsModule extends ReactContextBaseJavaModule {
    private static final String TAG = "AudioHapticsModule";
    private static final String SUPPORTED_PROFILE = "DFO_R2_15_C1";
    private static final long MAX_SAFE_JS_INTEGER = 9_007_199_254_740_991L;
    private static final long OUTPUT_INTERVAL_MS = 15L;

    private final Object sessionLock = new Object();
    private final GamepadManager gamepadManager;
    private final Handler outputHandler = new Handler(Looper.getMainLooper());
    private long activeGeneration = -1L;
    private int rumbleIntensity = 3;
    private boolean audioContributionActive;
    private HandlerThread demoThread;
    private Handler demoHandler;
    private Runnable demoProducer;
    private final Runnable outputTick = new Runnable() {
        @Override
        public void run() {
            synchronized (sessionLock) {
                if (activeGeneration < 0L) {
                    return;
                }
                long packed = AudioHapticsBridge.pollNativeOutput();
                boolean active = (packed & (1L << 16)) != 0L;
                int low = (int) (packed & 0xffL);
                int high = (int) ((packed >>> 8) & 0xffL);
                if (active && (low > 0 || high > 0)) {
                    gamepadManager.updateAudioRumble(low, high, rumbleIntensity);
                    audioContributionActive = true;
                } else if (audioContributionActive) {
                    gamepadManager.clearAudioRumble();
                    audioContributionActive = false;
                }
                outputHandler.postDelayed(this, OUTPUT_INTERVAL_MS);
            }
        }
    };

    public AudioHapticsModule(
            ReactApplicationContext reactContext,
            GamepadManager gamepadManager) {
        super(reactContext);
        this.gamepadManager = gamepadManager;
    }

    @Override
    public String getName() {
        return "AudioHapticsModule";
    }

    @ReactMethod
    public void startNativeSession(
            String profile,
            int legacyThreshold,
            int intensity,
            double generationValue) {
        long generation = parseGeneration(generationValue);
        synchronized (sessionLock) {
            stopLocked();
            if (generation < 0L || !SUPPORTED_PROFILE.equals(profile)) {
                Log.w(TAG, "Ignoring invalid audio haptics session profile or generation");
                return;
            }
            rumbleIntensity = clampIntensity(intensity);
            if (AudioHapticsBridge.startNativeSession(generation, legacyThreshold)) {
                activeGeneration = generation;
                outputHandler.post(outputTick);
            }
        }
    }

    @ReactMethod
    public void configureNativeSession(
            int legacyThreshold,
            int intensity,
            double generationValue) {
        long generation = parseGeneration(generationValue);
        synchronized (sessionLock) {
            if (generation < 0L || activeGeneration != generation) {
                return;
            }
            rumbleIntensity = clampIntensity(intensity);
            AudioHapticsBridge.configureNativeSession(generation, legacyThreshold);
        }
    }

    @ReactMethod
    public void stopNativeSession(double generationValue) {
        long generation = parseGeneration(generationValue);
        synchronized (sessionLock) {
            if (generation < 0L || activeGeneration != generation) {
                return;
            }
            stopLocked();
        }
    }

    @ReactMethod
    public void startDemo(
            int legacyThreshold,
            int intensity,
            double generationValue) {
        long generation = parseGeneration(generationValue);
        synchronized (sessionLock) {
            stopLocked();
            if (generation < 0L) {
                Log.w(TAG, "Ignoring invalid audio haptics demo generation");
                return;
            }
            rumbleIntensity = clampIntensity(intensity);
            if (!AudioHapticsBridge.startNativeSession(generation, legacyThreshold)) {
                Log.w(TAG, "Unable to start audio haptics demo session");
                return;
            }
            activeGeneration = generation;
            outputHandler.post(outputTick);
            startDemoProducerLocked(generation);
        }
    }

    @Override
    public void invalidate() {
        synchronized (sessionLock) {
            stopLocked();
        }
        super.invalidate();
    }

    private void stopLocked() {
        boolean wasActive = activeGeneration >= 0L
                || AudioHapticsBridge.isAcceptingPcm()
                || demoThread != null;
        if (!wasActive) {
            return;
        }
        activeGeneration = -1L;
        outputHandler.removeCallbacks(outputTick);
        stopDemoProducerLocked();
        AudioHapticsBridge.stopNativeSession();
        if (audioContributionActive) {
            audioContributionActive = false;
            gamepadManager.clearAudioRumble();
        }
    }

    private void startDemoProducerLocked(long generation) {
        HandlerThread thread = new HandlerThread("AudioHapticsDemo");
        thread.start();
        Handler handler = new Handler(thread.getLooper());
        Runnable producer = new Runnable() {
            private final ByteBuffer pcm = AudioHapticsDemoPcm.allocateBuffer();
            private int tick;

            @Override
            public void run() {
                synchronized (sessionLock) {
                    if (activeGeneration != generation
                            || demoHandler != handler
                            || demoProducer != this) {
                        return;
                    }
                }
                if (tick >= AudioHapticsDemoPcm.DURATION_TICKS) {
                    outputHandler.post(() -> {
                        synchronized (sessionLock) {
                            if (activeGeneration == generation) {
                                stopLocked();
                            }
                        }
                    });
                    return;
                }

                AudioHapticsDemoPcm.fillTick(pcm, tick);
                int result = AudioHapticsBridge.offerPcm(
                        pcm,
                        0,
                        pcm.remaining(),
                        AudioHapticsDemoPcm.SAMPLE_RATE,
                        AudioHapticsDemoPcm.CHANNELS,
                        AudioFormat.ENCODING_PCM_16BIT);
                if (result < 0 && result != -6) {
                    Log.w(TAG, "Stopping audio haptics demo after PCM rejection: " + result);
                    outputHandler.post(() -> {
                        synchronized (sessionLock) {
                            if (activeGeneration == generation) {
                                stopLocked();
                            }
                        }
                    });
                    return;
                }
                tick += 1;
                handler.postDelayed(this, 10L);
            }
        };
        demoThread = thread;
        demoHandler = handler;
        demoProducer = producer;
        handler.post(producer);
    }

    private void stopDemoProducerLocked() {
        Handler handler = demoHandler;
        Runnable producer = demoProducer;
        HandlerThread thread = demoThread;
        demoHandler = null;
        demoProducer = null;
        demoThread = null;
        if (handler != null && producer != null) {
            handler.removeCallbacks(producer);
        }
        if (thread != null) {
            thread.quitSafely();
        }
    }

    private static long parseGeneration(double value) {
        if (Double.isNaN(value)
                || Double.isInfinite(value)
                || value < 1.0
                || value > MAX_SAFE_JS_INTEGER
                || value != Math.rint(value)) {
            return -1L;
        }
        return (long) value;
    }

    private static int clampIntensity(int value) {
        return Math.max(1, Math.min(5, value));
    }
}
