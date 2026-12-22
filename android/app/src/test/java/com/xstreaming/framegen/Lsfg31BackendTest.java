package com.xstreaming.framegen;

import static com.xstreaming.framegen.Lsfg31Backend.*;
import static org.junit.Assert.*;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import org.junit.Test;

public class Lsfg31BackendTest {
    @Test public void autoUsesTheFilesActuallyInstalled() {
        assertArrayEquals(new Lsfg31Backend[]{VULKAN, CLASSIC}, AUTO.candidates(true, true));
        assertArrayEquals(new Lsfg31Backend[]{CLASSIC}, AUTO.candidates(false, true));
        assertArrayEquals(new Lsfg31Backend[]{VULKAN}, AUTO.candidates(true, false));
        assertEquals(0, AUTO.candidates(false, false).length);
    }

    @Test public void autoTriesClassicOnlyAfterRecoverableFailure() {
        List<Lsfg31Backend> calls = new ArrayList<>();
        assertEquals(CLASSIC, start(AUTO.candidates(true, true), backend -> {
            calls.add(backend);
            return backend == VULKAN ? 1 : 0;
        }));
        assertEquals(Arrays.asList(VULKAN, CLASSIC), calls);
        calls.clear();
        assertEquals(VULKAN, start(AUTO.candidates(true, true), backend -> {
            calls.add(backend);
            return 0;
        }));
        assertEquals(Arrays.asList(VULKAN), calls);
    }

    @Test public void bothFailuresEndWithoutALoop() {
        List<Lsfg31Backend> calls = new ArrayList<>();
        assertNull(start(AUTO.candidates(true, true), backend -> {
            calls.add(backend);
            return -41;
        }));
        assertEquals(Arrays.asList(VULKAN, CLASSIC), calls);
    }

    @Test public void neverRetryAnAlreadyInitializedSession() {
        List<Lsfg31Backend> calls = new ArrayList<>();
        assertNull(start(AUTO.candidates(true, true), backend -> {
            calls.add(backend);
            return -40;
        }));
        assertEquals(Arrays.asList(VULKAN), calls);
    }

    @Test public void manualChoicesNeverSubstituteAnotherBackend() {
        assertArrayEquals(new Lsfg31Backend[]{CLASSIC}, CLASSIC.candidates(true, true));
        assertArrayEquals(new Lsfg31Backend[]{VULKAN}, VULKAN.candidates(true, true));
        assertEquals(0, VULKAN.candidates(false, true).length);
        assertEquals(0, CLASSIC.candidates(true, false).length);
    }
}
