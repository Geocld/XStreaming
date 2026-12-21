package com.xstreaming.framegen;

import java.io.EOFException;
import java.io.File;
import java.io.RandomAccessFile;

/** Both runtime files coexist. The selected model determines the private storage slot. */
public enum LsfgAsset {
    V4("Lossless.dll", "lsfg4.dll"),
    V31("lsfg-vk.dll", "lsfg-vk.dll");

    public static final long MAX_FILE_SIZE = 64L * 1024L * 1024L;
    public final String file, slot, required;

    LsfgAsset(String file, String slot) {
        this.file = file;
        this.slot = slot;
        this.required = "Import " + file;
    }

    public static LsfgAsset forModel(boolean legacy) { return legacy ? V31 : V4; }

    public static LsfgAsset forImport(String name) {
        for (LsfgAsset a : values()) if (a.file.equalsIgnoreCase(name)) return a;
        throw new IllegalArgumentException("Select lsfg-vk.dll (3.1) or Lossless.dll (4.0)");
    }

    public boolean acceptsStoredSize(long size) {
        return size > 0 && size <= MAX_FILE_SIZE;
    }

    /** Capability check only; no build number, exact size or digest is pinned. */
    public boolean acceptsContents(File dll) {
        return this != V4 || PeResources.hasLsfg4Model(dll);
    }

    private static final class PeResources implements AutoCloseable {
        private static final long HIGH_BIT = 0x80000000L;
        private final RandomAccessFile file;
        private final long length;
        private long root;

        private PeResources(File source) throws Exception {
            file = new RandomAccessFile(source, "r");
            length = file.length();
            long pe = u32(0x3c);
            require(u16(0) == 0x5a4d && u32(pe) == 0x4550);
            int sections = u16(pe + 6);
            int optionalSize = u16(pe + 20);
            long optional = pe + 24;
            require(u16(optional) == 0x20b && optionalSize >= 136);
            long resourceRva = u32(optional + 128);
            long firstSection = optional + optionalSize;
            for (int i = 0; i < sections; i++) {
                long section = firstSection + 40L * i;
                long virtualAddress = u32(section + 12);
                long rawSize = u32(section + 16);
                if (resourceRva >= virtualAddress && resourceRva - virtualAddress < rawSize) {
                    root = u32(section + 20) + resourceRva - virtualAddress;
                    break;
                }
            }
            require(root > 0);
        }

        static boolean hasLsfg4Model(File source) {
            try (PeResources pe = new PeResources(source)) {
                long rcData = pe.find(pe.root, 10, true);
                for (int id = 401; id <= 432; id++) pe.find(rcData, id, true);
                return true;
            } catch (Exception ignored) {
                return false;
            }
        }

        private long find(long directory, long id, boolean subdirectory) throws Exception {
            int count = u16(directory + 12) + u16(directory + 14);
            require(count <= (length - directory - 16) / 8);
            for (int i = 0; i < count; i++) {
                long entry = directory + 16L + 8L * i;
                if (u32(entry) != id) continue;
                long value = u32(entry + 4);
                require(((value & HIGH_BIT) != 0) == subdirectory);
                return root + (value & ~HIGH_BIT);
            }
            throw new EOFException("Missing PE resource " + id);
        }

        private int u16(long offset) throws Exception {
            require(offset >= 0 && offset <= length - 2);
            file.seek(offset);
            return file.readUnsignedByte() | file.readUnsignedByte() << 8;
        }

        private long u32(long offset) throws Exception {
            require(offset >= 0 && offset <= length - 4);
            file.seek(offset);
            return Integer.toUnsignedLong(Integer.reverseBytes(file.readInt()));
        }

        private static void require(boolean condition) throws EOFException {
            if (!condition) throw new EOFException("Invalid PE resource layout");
        }

        @Override
        public void close() throws Exception {
            file.close();
        }
    }
}
