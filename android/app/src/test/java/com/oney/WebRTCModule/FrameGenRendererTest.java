package com.oney.WebRTCModule;

import org.junit.Test;

import java.lang.reflect.InvocationTargetException;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

import static org.junit.Assert.*;

public class FrameGenRendererTest {
    private final List<String> calls = new ArrayList<>();
    private final List<Throwable> errors = new ArrayList<>();

    private boolean initialize(FrameGenRenderer.DrawerInit drawer) {
        return FrameGenRenderer.initialize(drawer, () -> calls.add("release"),
                () -> calls.add("plain"), errors::add);
    }

    @Test public void successfulDrawerIsNotReinitialized() {
        assertTrue(initialize(() -> true));
        assertTrue(calls.isEmpty());
        assertTrue(errors.isEmpty());
    }

    @Test public void noRecordableConfigUsesPlainRenderer() {
        assertFalse(initialize(() -> false));
        assertEquals(Arrays.asList("release", "plain"), calls);
        assertTrue(errors.isEmpty());
    }

    @Test public void failedEglInitReleasesBeforeRetryAndLogsOriginalCause() {
        RuntimeException cause = new RuntimeException("Unable to find any matching EGL config");
        assertFalse(initialize(() -> { throw new InvocationTargetException(cause); }));
        assertEquals(Arrays.asList("release", "plain"), calls);
        assertEquals(1, errors.size());
        assertSame(cause, errors.get(0));
    }

    @Test public void missingDrawerClassAlsoFallsBack() {
        assertFalse(initialize(() -> { throw new NoClassDefFoundError("GlDrawer"); }));
        assertEquals(Arrays.asList("release", "plain"), calls);
        assertTrue(errors.get(0) instanceof NoClassDefFoundError);
    }

    @Test public void failedPlainInitIsCleanedUpAndCannotAttachASink() {
        RuntimeException failure = new IllegalStateException("EGL unavailable");
        try {
            FrameGenRenderer.initialize(() -> false, () -> calls.add("release"),
                    () -> { calls.add("plain"); throw failure; }, errors::add);
            fail("An unusable renderer must not be returned");
        } catch (RuntimeException ex) {
            assertSame(failure, ex);
        }
        assertEquals(Arrays.asList("release", "plain", "release"), calls);
    }
}
