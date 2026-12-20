package com.xstreaming.framegen;

/** Both runtime files coexist. The filename selects the layout, never the active model. */
public enum LsfgAsset {
    V4("Lossless.dll", "lsfg4.dll", 6267904, "27515791",
            "91bf76c28891de37b93ebf34c21b4f195da518a0a6f69e9f5dd642e04bb0d540"),
    V31("lsfg-vk.dll", "lsfg-vk.dll", 2143232, "24979361",
            "d22b2d3f77b31fb7926a08dec2a118c6e83ba6e772fe0f16476abf986c865804");

    public final String file, slot, required;
    public final int size;
    private final String hash;
    LsfgAsset(String file, String slot, int size, String build, String hash) {
        this.file = file;
        this.slot = slot;
        this.size = size;
        this.hash = hash;
        this.required = "Import " + file + " (Steam " + build + ")";
    }
    public static LsfgAsset forModel(boolean legacy) { return legacy ? V31 : V4; }
    public static LsfgAsset forImport(String name) {
        for (LsfgAsset a : values()) if (a.file.equalsIgnoreCase(name)) return a;
        throw new IllegalArgumentException("Select lsfg-vk.dll (3.1) or Lossless.dll (4.0)");
    }
    public boolean matchesLayout(String sha256) { return hash.equalsIgnoreCase(sha256); }
}
