package com.xstreaming.framegen;

/** Only the tested Vulkan resource layout is accepted, before any shader reaches the driver. */
public final class LsfgAsset {
    public static final String CLASSIC = "Lossless.dll";
    public static final String VULKAN = "lsfg-vk.dll";
    private static final String VULKAN_SHA256 =
            "d22b2d3f77b31fb7926a08dec2a118c6e83ba6e772fe0f16476abf986c865804";

    private LsfgAsset() {}

    public static String canonicalName(String displayName) {
        if (VULKAN.equalsIgnoreCase(displayName)) return VULKAN;
        if (CLASSIC.equalsIgnoreCase(displayName)) return CLASSIC;
        throw new IllegalArgumentException("Select Lossless.dll or lsfg-vk.dll");
    }

    public static boolean matchesLayout(String name, String sha256) {
        boolean knownVulkan = VULKAN_SHA256.equalsIgnoreCase(sha256);
        return knownVulkan ? VULKAN.equals(name) : CLASSIC.equals(name);
    }
}
