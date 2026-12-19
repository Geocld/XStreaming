package com.xstreaming.framegen;

/** Distinguish startup, first-output timeout and a stalled active renderer. */
public final class FrameOutputMonitor {
    public enum State { WAITING, VISIBLE, NO_OUTPUT, STALLED }

    private State state = State.WAITING;
    private long posted;
    private long progressMs;

    public void reset(long nowMs, long postedFrames) {
        state = State.WAITING;
        posted = postedFrames;
        progressMs = nowMs;
    }

    public State state() {
        return state;
    }

    public State update(long nowMs, long postedFrames, boolean expectingOutput) {
        if (postedFrames > posted) {
            posted = postedFrames;
            progressMs = nowMs;
            state = State.VISIBLE;
        } else if (state == State.VISIBLE && nowMs - progressMs > 1500) {
            state = State.STALLED;
        } else if (state == State.WAITING) {
            if (!expectingOutput) progressMs = nowMs;
            else if (nowMs - progressMs > 5000) state = State.NO_OUTPUT;
        }
        return state;
    }
}
