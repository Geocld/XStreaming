package com.xstreaming.framegen;

import java.io.EOFException;
import java.io.File;
import java.io.InputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.StandardCopyOption;
import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;

/** Both runtime files coexist. The resource layout determines the private storage slot. */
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
        return PeResources.matches(dll, this == V4 ? 401 : 0, this == V4 ? 432 : 98);
    }

    public static boolean hasClassic(File dll) {
        return PeResources.matches(dll, 255, 279);
    }

    /** Inspect a private temporary file before replacing either installed model. */
    public static LsfgAsset install(InputStream input, File directory) throws IOException {
        if (!directory.isDirectory() && !directory.mkdirs() && !directory.isDirectory())
            throw new IOException("Cannot create LSFG directory");
        File temp = File.createTempFile("lsfg", ".importing", directory);
        try {
            try (FileOutputStream output = new FileOutputStream(temp)) {
                byte[] buffer = new byte[64 * 1024];
                long total = 0;
                int n;
                while ((n = input.read(buffer)) != -1) {
                    if ((total += n) > MAX_FILE_SIZE) throw new IOException("DLL exceeds 64 MiB");
                    output.write(buffer, 0, n);
                }
                output.getFD().sync();
            }
            for (LsfgAsset asset : values()) {
                if (!asset.acceptsContents(temp)) continue;
                Files.move(temp.toPath(), new File(directory, asset.slot).toPath(),
                        StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
                return asset;
            }
            return null;
        } finally {
            Files.deleteIfExists(temp.toPath());
        }
    }

    private static final class PeResources {
        private static final long HIGH_BIT = 0x80000000L;
        private final RandomAccessFile source;
        private final ByteBuffer window = ByteBuffer.allocate(8192).order(ByteOrder.LITTLE_ENDIAN);
        private long base = -window.capacity();
        private final long resourceRva;
        private final long length;
        private long root;

        private PeResources(RandomAccessFile source) throws Exception {
            length = source.length();
            require(length >= 64 && length <= MAX_FILE_SIZE);
            this.source = source;
            long pe = u32(0x3c);
            require(u16(0) == 0x5a4d && u32(pe) == 0x4550);
            int sections = u16(pe + 6);
            int optionalSize = u16(pe + 20);
            long optional = pe + 24;
            require(u16(optional) == 0x20b && optionalSize >= 136);
            resourceRva = u32(optional + 128);
            require(sections <= 96 && resourceRva != 0);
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

        static boolean matches(File source, int first, int last) {
            try (RandomAccessFile input = new RandomAccessFile(source, "r")) {
                PeResources pe = new PeResources(input);
                long rcData = pe.find(pe.root, 10, true);
                for (int id = first; id <= last; id++) {
                    if (first == 0 && id == 2) continue;
                    long entry = pe.find(pe.find(rcData, id, true), 1033, false);
                    long start = pe.root + pe.u32(entry) - pe.resourceRva;
                    long size = pe.u32(entry + 4);
                    require(start >= pe.root && size >= 20 && size <= 1024 * 1024
                            && start <= pe.length - size);
                    if (first == 0) {
                        require(size % 4 == 0 && pe.u32(start) == 0x07230203);
                    } else {
                        require(size >= 32 && pe.u32(start) == 0x43425844
                                && pe.u32(start + 24) == size);
                    }
                }
                return true;
            } catch (Exception ignored) {
                return false;
            }
        }

        private long find(long directory, long id, boolean subdirectory) throws Exception {
            int count = u16(directory + 12) + u16(directory + 14);
            require(count <= 4096 && count <= (length - directory - 16) / 8);
            for (int i = 0; i < count; i++) {
                long entry = directory + 16L + 8L * i;
                long key = u32(entry);
                if (id == 0 && (key & HIGH_BIT) != 0) {
                    long name = root + (key & ~HIGH_BIT);
                    if (u16(name) != 0 && (u16(name) != 1 || u16(name + 2) != '0')) continue;
                } else if (id == 0 || key != id) continue;
                long value = u32(entry + 4);
                require(((value & HIGH_BIT) != 0) == subdirectory);
                return root + (value & ~HIGH_BIT);
            }
            throw new EOFException("Missing PE resource " + id);
        }

        // Read only the directory and payload headers. A mapping can outlive the
        // channel and prevent an atomic replacement on Windows test hosts.
        private int position(long offset, int size) throws IOException {
            require(offset >= 0 && offset <= length - size);
            if (offset < base || offset - base > window.capacity() - size) {
                base = offset & ~4095L;
                source.seek(base);
                source.readFully(window.array(), 0, (int) Math.min(length - base, window.capacity()));
            }
            return (int) (offset - base);
        }

        private int u16(long offset) throws IOException {
            return window.getShort(position(offset, 2)) & 0xffff;
        }

        private long u32(long offset) throws IOException {
            return Integer.toUnsignedLong(window.getInt(position(offset, 4)));
        }

        private static void require(boolean condition) throws EOFException {
            if (!condition) throw new EOFException("Invalid PE resource layout");
        }

    }
}
