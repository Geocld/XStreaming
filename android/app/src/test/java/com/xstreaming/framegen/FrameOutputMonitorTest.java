package com.xstreaming.framegen;

import org.junit.Test;
import static org.junit.Assert.assertEquals;
import static com.xstreaming.framegen.FrameOutputMonitor.State.*;

public class FrameOutputMonitorTest {
    private final FrameOutputMonitor monitor = new FrameOutputMonitor();

    @Test public void onlyTimeOutWhenOutputIsExpectedAndRecoverOnFirstFrame() {
        monitor.reset(0, 0);
        assertEquals(WAITING, monitor.update(8000, 0, false));
        assertEquals(WAITING, monitor.update(13000, 0, true));
        assertEquals(NO_OUTPUT, monitor.update(13001, 0, true));
        assertEquals(VISIBLE, monitor.update(14000, 1, true));
    }

    @Test public void normalStallRecoveryAndRestart() {
        monitor.reset(10, 1);
        assertEquals(VISIBLE, monitor.update(100, 2, true));
        assertEquals(VISIBLE, monitor.update(1600, 2, true));
        assertEquals(STALLED, monitor.update(1601, 2, true));
        assertEquals(VISIBLE, monitor.update(1700, 3, true));
        monitor.reset(1800, 0);
        assertEquals(WAITING, monitor.update(2000, 0, true));
    }
}
