package com.xstreaming.framegen;

/** The preference is independent of the last backend that actually started. */
public enum Lsfg31Backend {
    AUTO, VULKAN, CLASSIC;

    public Lsfg31Backend[] candidates(boolean dedicated, boolean classic) {
        if (this == AUTO && dedicated && classic) return new Lsfg31Backend[]{VULKAN, CLASSIC};
        if (this != CLASSIC && dedicated) return new Lsfg31Backend[]{VULKAN};
        if (this != VULKAN && classic) return new Lsfg31Backend[]{CLASSIC};
        return new Lsfg31Backend[0];
    }

    public interface Initializer {
        int start(Lsfg31Backend backend);
    }

    public static Lsfg31Backend start(Lsfg31Backend[] order, Initializer initializer) {
        for (Lsfg31Backend backend : order) {
            int rc = initializer.start(backend);
            if (rc == 0) return backend;
            // Only retry after a failed session, model or buffer allocation.
            // These paths clean up before returning (lsfg_render_loop.hpp).
            if (rc != -41 && rc != -42 && rc != -43 && rc != 1) break;
        }
        return null;
    }
}
