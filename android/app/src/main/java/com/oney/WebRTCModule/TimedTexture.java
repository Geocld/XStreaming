package com.oney.WebRTCModule;

import android.graphics.Matrix;
import org.webrtc.VideoFrame;

/**
 * EglRenderer may replace a queued frame before drawing it. Carry its own
 * timestamp to drawOes through getTextureId(), called on the drawer thread.
 * Delegate references to the decoder buffer without retaining pixel data.
 */
final class TimedTexture implements VideoFrame.TextureBuffer {
    private final VideoFrame.TextureBuffer texture;
    private final long timestamp;
    private final Stamp stamp;

    static final class Stamp {
        long timestamp;
        long take() {
            long result = timestamp;
            timestamp = 0;
            return result;
        }
    }

    TimedTexture(VideoFrame.TextureBuffer texture, long timestamp, Stamp stamp) {
        this.texture = texture;
        this.timestamp = timestamp;
        this.stamp = stamp;
    }

    @Override public int getTextureId() {
        stamp.timestamp = timestamp;
        return texture.getTextureId();
    }

    @Override public Type getType() { return texture.getType(); }
    @Override public Matrix getTransformMatrix() { return texture.getTransformMatrix(); }
    @Override public int getWidth() { return texture.getWidth(); }
    @Override public int getHeight() { return texture.getHeight(); }
    @Override public void retain() { texture.retain(); }
    @Override public void release() { texture.release(); }
    @Override public VideoFrame.I420Buffer toI420() { return texture.toI420(); }
    @Override public VideoFrame.Buffer cropAndScale(int x, int y, int w, int h, int outW, int outH) {
        return texture.cropAndScale(x, y, w, h, outW, outH);
    }
}
