package com.xstreaming.framegen;

import static org.junit.Assert.*;
import org.junit.Test;

public class LsfgAssetTest {
    @Test public void bothLayoutsHaveIndependentSlots() {
        LsfgAsset old = LsfgAsset.forImport("LSFG-VK.DLL");
        LsfgAsset current = LsfgAsset.forImport("Lossless.dll");
        assertSame(LsfgAsset.forModel(true), old);
        assertSame(LsfgAsset.forModel(false), current);
        assertNotEquals(old.slot, current.slot);
        assertTrue(old.acceptsStoredSize(1));
        assertTrue(current.acceptsStoredSize(LsfgAsset.MAX_FILE_SIZE));
        assertFalse(old.acceptsStoredSize(0));
        assertFalse(current.acceptsStoredSize(LsfgAsset.MAX_FILE_SIZE + 1));
    }
}
