package com.xstreaming.framegen;

import org.junit.Test;
import static org.junit.Assert.*;

public class LsfgAssetTest {
    @Test public void canonicalizesOnlyTheTwoSupportedNames() {
        assertEquals("lsfg-vk.dll", LsfgAsset.canonicalName("LSFG-VK.DLL"));
        assertEquals("Lossless.dll", LsfgAsset.canonicalName("lossless.dll"));
    }

    @Test(expected = IllegalArgumentException.class)
    public void rejectsUnknownFiles() {
        LsfgAsset.canonicalName("../lsfg-vk.dll");
    }

    @Test public void requiresTheKnownLayoutOnlyForTheVulkanBranch() {
        String steam24979361 = "d22b2d3f77b31fb7926a08dec2a118c6e83ba6e772fe0f16476abf986c865804";
        assertTrue(LsfgAsset.matchesLayout("lsfg-vk.dll", steam24979361));
        assertFalse(LsfgAsset.matchesLayout("Lossless.dll", steam24979361));
        assertFalse(LsfgAsset.matchesLayout("lsfg-vk.dll", "unknown"));
        assertTrue(LsfgAsset.matchesLayout("Lossless.dll", "legacy"));
    }
}
