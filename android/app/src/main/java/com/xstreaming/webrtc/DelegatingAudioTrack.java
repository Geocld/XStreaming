package com.xstreaming.webrtc;

import android.media.AudioAttributes;
import android.media.AudioFormat;
import android.media.AudioManager;
import android.media.AudioTrack;
import android.os.Build;
import android.os.SystemClock;
import android.util.Log;

import androidx.annotation.NonNull;

import com.xstreaming.audiohaptics.AudioHapticsBridge;
import com.xstreaming.recording.GameRecorder;

import java.nio.ByteBuffer;
import java.util.concurrent.atomic.AtomicLong;

public class DelegatingAudioTrack extends AudioTrack {
    private static final String TAG = "DelegatingAudioTrack";
    private static final long WARNING_INTERVAL_MS = 5_000L;
    private static final int HAPTICS_STALE_GENERATION = -2;
    private static final int HAPTICS_BUSY = -6;
    private static final AtomicLong NEXT_WARNING_MS = new AtomicLong(0L);
    private final AudioTrack mDelegate;
    private final int mEncoding;
    private final int mSampleRate;
    private final int mChannelCount;

    public DelegatingAudioTrack(@NonNull AudioTrack delegate) {
        super(
                getSafeAttributes(delegate),
                getSafeFormat(delegate),
                Math.max(4096, getSafeBufferSize(delegate)),
                AudioTrack.MODE_STREAM,
                AudioManager.AUDIO_SESSION_ID_GENERATE
        );
        this.mDelegate = delegate;
        this.mEncoding = getSafeEncoding(delegate);
        this.mSampleRate = delegate.getSampleRate() > 0 ? delegate.getSampleRate() : 48000;
        this.mChannelCount = delegate.getChannelCount() > 0 ? delegate.getChannelCount() : 2;
        try {
            super.pause();
        } catch (Throwable ignored) {
        }
    }

    private static AudioAttributes getSafeAttributes(AudioTrack delegate) {
        try {
            AudioAttributes attr = delegate.getAudioAttributes();
            if (attr != null) {
                return attr;
            }
        } catch (Throwable ignored) {
        }
        return new AudioAttributes.Builder()
                .setUsage(AudioAttributes.USAGE_GAME)
                .setContentType(AudioAttributes.CONTENT_TYPE_MUSIC)
                .build();
    }

    private static AudioFormat getSafeFormat(AudioTrack delegate) {
        try {
            AudioFormat format = delegate.getFormat();
            if (format != null) {
                return format;
            }
        } catch (Throwable ignored) {
        }
        int sr = delegate.getSampleRate() > 0 ? delegate.getSampleRate() : 48000;
        int ch = delegate.getChannelCount() == 1 ? AudioFormat.CHANNEL_OUT_MONO : AudioFormat.CHANNEL_OUT_STEREO;
        return new AudioFormat.Builder()
                .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                .setSampleRate(sr)
                .setChannelMask(ch)
                .build();
    }

    private static int getSafeBufferSize(AudioTrack delegate) {
        try {
            int capacity = delegate.getBufferCapacityInFrames();
            if (capacity > 0) {
                return capacity * 4;
            }
        } catch (Throwable ignored) {
        }
        return 8192;
    }

    private static int getSafeEncoding(AudioTrack delegate) {
        try {
            AudioFormat format = delegate.getFormat();
            if (format != null && format.getEncoding() != AudioFormat.ENCODING_INVALID) {
                return format.getEncoding();
            }
        } catch (Throwable ignored) {
        }
        try {
            int encoding = delegate.getAudioFormat();
            if (encoding != AudioFormat.ENCODING_INVALID) {
                return encoding;
            }
        } catch (Throwable ignored) {
        }
        return AudioFormat.ENCODING_PCM_16BIT;
    }

    private void interceptPcm(ByteBuffer source, int offsetInBytes, int sizeInBytes) {
        if (sizeInBytes <= 0) {
            return;
        }
        if (GameRecorder.getInstance().isRecording()) {
            try {
                ByteBuffer recordingBuffer = source.duplicate();
                recordingBuffer.position(offsetInBytes);
                recordingBuffer.limit(offsetInBytes + sizeInBytes);
                GameRecorder.getInstance().feedPcmAudio(
                        recordingBuffer,
                        System.nanoTime() / 1000L,
                        mSampleRate,
                        mChannelCount);
            } catch (Throwable error) {
                logInterceptFailure("Error intercepting PCM for recording", error);
            }
        }

        if (!AudioHapticsBridge.isAcceptingPcm()) {
            return;
        }
        try {
            ByteBuffer hapticsBuffer = source.duplicate();
            hapticsBuffer.position(offsetInBytes);
            hapticsBuffer.limit(offsetInBytes + sizeInBytes);
            int result = AudioHapticsBridge.offerPcm(
                    hapticsBuffer,
                    offsetInBytes,
                    sizeInBytes,
                    mSampleRate,
                    mChannelCount,
                    mEncoding);
            if (result < 0
                    && result != HAPTICS_STALE_GENERATION
                    && result != HAPTICS_BUSY) {
                logInterceptFailure("Audio haptics rejected PCM with code " + result, null);
            }
        } catch (Throwable error) {
            logInterceptFailure("Error intercepting PCM for audio haptics", error);
        }
    }

    private static void logInterceptFailure(String message, Throwable error) {
        long now = SystemClock.elapsedRealtime();
        long next = NEXT_WARNING_MS.get();
        if (now < next || !NEXT_WARNING_MS.compareAndSet(next, now + WARNING_INTERVAL_MS)) {
            return;
        }
        if (error == null) {
            Log.w(TAG, message);
        } else {
            Log.w(TAG, message, error);
        }
    }

    @Override
    public int write(@NonNull ByteBuffer audioData, int sizeInBytes, int writeMode) {
        int position = audioData.position();
        int capturedBytes = Math.min(Math.max(sizeInBytes, 0), audioData.remaining());
        if (capturedBytes > 0) {
            interceptPcm(audioData, position, capturedBytes);
        }
        return mDelegate.write(audioData, sizeInBytes, writeMode);
    }

    @Override
    public int write(@NonNull byte[] audioData, int offsetInBytes, int sizeInBytes) {
        try {
            interceptPcm(ByteBuffer.wrap(audioData), offsetInBytes, sizeInBytes);
        } catch (Throwable error) {
            logInterceptFailure("Error intercepting PCM byte array", error);
        }
        return mDelegate.write(audioData, offsetInBytes, sizeInBytes);
    }

    @Override
    public int write(@NonNull byte[] audioData, int offsetInBytes, int sizeInBytes, int writeMode) {
        try {
            interceptPcm(ByteBuffer.wrap(audioData), offsetInBytes, sizeInBytes);
        } catch (Throwable error) {
            logInterceptFailure("Error intercepting PCM byte array", error);
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.M) {
            return mDelegate.write(audioData, offsetInBytes, sizeInBytes, writeMode);
        }
        return mDelegate.write(audioData, offsetInBytes, sizeInBytes);
    }

    @Override
    public int write(@NonNull short[] audioData, int offsetInShorts, int sizeInShorts) {
        return mDelegate.write(audioData, offsetInShorts, sizeInShorts);
    }

    @Override
    public void play() {
        mDelegate.play();
    }

    @Override
    public void stop() {
        mDelegate.stop();
    }

    @Override
    public void pause() {
        mDelegate.pause();
    }

    @Override
    public void flush() {
        mDelegate.flush();
    }

    @Override
    public void release() {
        mDelegate.release();
        try {
            super.release();
        } catch (Throwable ignored) {
        }
    }

    @Override
    public int getState() {
        return mDelegate.getState();
    }

    @Override
    public int getPlayState() {
        return mDelegate.getPlayState();
    }

    @Override
    public int getBufferSizeInFrames() {
        return mDelegate.getBufferSizeInFrames();
    }

    @Override
    public int getBufferCapacityInFrames() {
        return mDelegate.getBufferCapacityInFrames();
    }

    @Override
    public int getUnderrunCount() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.N) {
            return mDelegate.getUnderrunCount();
        }
        return 0;
    }

    @Override
    public int setBufferSizeInFrames(int bufferSizeInFrames) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.N) {
            return mDelegate.setBufferSizeInFrames(bufferSizeInFrames);
        }
        return 0;
    }

    @Override
    public int getPlaybackRate() {
        return mDelegate.getPlaybackRate();
    }

    @Override
    public int setPlaybackRate(int hz) {
        return mDelegate.setPlaybackRate(hz);
    }

    @Override
    public int getSampleRate() {
        return mDelegate.getSampleRate();
    }

    @Override
    public int getChannelCount() {
        return mDelegate.getChannelCount();
    }

    @Override
    public int getChannelConfiguration() {
        return mDelegate.getChannelConfiguration();
    }

    @Override
    public int getAudioFormat() {
        return mDelegate.getAudioFormat();
    }

    @Override
    public AudioFormat getFormat() {
        return mDelegate.getFormat();
    }

    @Override
    public AudioAttributes getAudioAttributes() {
        return mDelegate.getAudioAttributes();
    }

    @Override
    public int setVolume(float gain) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.LOLLIPOP) {
            return mDelegate.setVolume(gain);
        }
        return 0;
    }

    @Override
    public int setStereoVolume(float leftGain, float rightGain) {
        return mDelegate.setStereoVolume(leftGain, rightGain);
    }

    @Override
    public int getPlaybackHeadPosition() {
        return mDelegate.getPlaybackHeadPosition();
    }
}
