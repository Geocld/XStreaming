package com.xstreaming.framegen;

/** GL thread only. Match the capture interval to the frame, even across live mode changes. */
public final class WfgInput {
    private static final long PROBE_TIMEOUT_NS = 750_000_000L;
    private final FrameSampler sampler = new FrameSampler();
    private FrameTimeline timeline;
    private int mode;
    private long startNs;

    /** A new reader or a manual/auto switch also invalidates the GPU cadence probe. */
    public boolean begin(FrameTimeline reader, int requested, long timeNs) {
        if (reader == timeline && requested == mode) return false;
        timeline = reader;
        mode = requested;
        startNs = timeNs;
        sampler.accept(timeNs, false);
        return true;
    }

    public boolean submit(long eglUs, long timeNs, FrameCadence cadence, boolean visible) {
        boolean probing = mode == 0 && cadence != null;
        int detected = probing ? cadence.fps() : 0;
        // Keep WebRTC visible during startup. A failed probe (null), ambiguous
        // static scene or active native surface must never stall playback.
        if (probing && detected == 0 && !visible && timeNs - startNs < PROBE_TIMEOUT_NS) {
            return false;
        }
        boolean filter = mode == 30 || (probing && cadence.dropAlternate());
        if (!sampler.accept(timeNs, filter)) return false;
        timeline.submit(eglUs, mode == 30 || detected == 30 ? 30 : 60, timeNs);
        return true;
    }
}
