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
        String h31 = "d22b2d3f77b31fb7926a08dec2a118c6e83ba6e772fe0f16476abf986c865804";
        String h4 = "91bf76c28891de37b93ebf34c21b4f195da518a0a6f69e9f5dd642e04bb0d540";
        assertTrue(old.matchesLayout(h31));
        assertTrue(current.matchesLayout(h4));
        assertFalse(current.matchesLayout(h31));
        assertFalse(old.matchesLayout(h4));
        assertFalse(old.matchesLayout(null));
    }
}
