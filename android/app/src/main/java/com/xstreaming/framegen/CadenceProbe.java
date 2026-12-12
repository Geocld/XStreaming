package com.xstreaming.framegen;

import static android.opengl.GLES30.*;

import java.nio.ByteBuffer;

/** GL thread only. The caller draws the decoded texture into a small private target. */
final class CadenceProbe {
    private static final int WIDTH = 96, HEIGHT = 54, BYTES = WIDTH * HEIGHT * 4;
    final FrameCadence cadence = new FrameCadence(WIDTH * HEIGHT);
    private final int[] framebuffer = new int[1], color = new int[1];
    private final int[] buffers = new int[3];
    private final long[] fences = new long[3], times = new long[3];
    private int head, size;
    private ByteBuffer direct;

    void begin(boolean es3) {
        if (framebuffer[0] == 0) {
            glGenFramebuffers(1, framebuffer, 0);
            glGenRenderbuffers(1, color, 0);
            glBindFramebuffer(GL_FRAMEBUFFER, framebuffer[0]);
            glBindRenderbuffer(GL_RENDERBUFFER, color[0]);
            glRenderbufferStorage(GL_RENDERBUFFER, es3 ? GL_RGBA8 : GL_RGBA4, WIDTH, HEIGHT);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color[0]);
            glBindRenderbuffer(GL_RENDERBUFFER, 0);
            if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
                throw new IllegalStateException("Incomplete cadence framebuffer");
            }
            if (es3) {
                glGenBuffers(buffers.length, buffers, 0);
                for (int buffer : buffers) {
                    glBindBuffer(GL_PIXEL_PACK_BUFFER, buffer);
                    glBufferData(GL_PIXEL_PACK_BUFFER, BYTES, null, GL_STREAM_READ);
                }
                glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
            } else {
                direct = ByteBuffer.allocateDirect(BYTES);
            }
        }
        glBindFramebuffer(GL_FRAMEBUFFER, framebuffer[0]);
        glViewport(0, 0, WIDTH, HEIGHT);
    }

    void capture(long timeNs) {
        if (direct != null) {
            direct.clear();
            glReadPixels(0, 0, WIDTH, HEIGHT, GL_RGBA, GL_UNSIGNED_BYTE, direct);
            cadence.sample(timeNs, direct);
            return;
        }
        // Process only completed transfers. Never wait for the GPU on the render thread.
        while (size > 0) {
            int status = glClientWaitSync(fences[head], 0, 0);
            if (status == GL_TIMEOUT_EXPIRED) break;
            if (status == GL_WAIT_FAILED) throw new IllegalStateException("Cadence fence failed");
            glBindBuffer(GL_PIXEL_PACK_BUFFER, buffers[head]);
            ByteBuffer mapped = (ByteBuffer) glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, BYTES, GL_MAP_READ_BIT);
            if (mapped == null) throw new IllegalStateException("Cadence readback failed");
            try {
                cadence.sample(times[head], mapped);
            } finally {
                glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
            }
            glDeleteSync(fences[head]);
            fences[head] = 0;
            head = (head + 1) % buffers.length;
            size--;
        }
        if (size == buffers.length) return;
        int tail = (head + size) % buffers.length;
        glBindBuffer(GL_PIXEL_PACK_BUFFER, buffers[tail]);
        glReadPixels(0, 0, WIDTH, HEIGHT, GL_RGBA, GL_UNSIGNED_BYTE, 0);
        times[tail] = timeNs;
        fences[tail] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        if (fences[tail] == 0) throw new IllegalStateException("No cadence fence");
        size++;
    }

    void end() {
        if (buffers[0] != 0) glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }

    void release() {
        for (long fence : fences) if (fence != 0) glDeleteSync(fence);
        if (buffers[0] != 0) glDeleteBuffers(buffers.length, buffers, 0);
        glDeleteRenderbuffers(1, color, 0);
        glDeleteFramebuffers(1, framebuffer, 0);
    }
}
