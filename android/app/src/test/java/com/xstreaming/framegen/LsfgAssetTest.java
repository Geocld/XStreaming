package com.xstreaming.framegen;

import static org.junit.Assert.*;
import java.io.ByteArrayInputStream;
import java.io.File;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.file.Files;
import org.junit.Rule;
import org.junit.Test;
import org.junit.rules.TemporaryFolder;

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

    @Rule public TemporaryFolder files = new TemporaryFolder();

    // Only container headers and resource signatures, no shader code.
    private static byte[] fixture(boolean v4, boolean classic, boolean dedicated) {
        ByteBuffer b = ByteBuffer.allocate(0x4000).order(ByteOrder.LITTLE_ENDIAN);
        b.putShort(0, (short) 0x5a4d).putInt(0x3c, 0x80).putInt(0x80, 0x4550);
        b.putShort(0x86, (short) 1).putShort(0x94, (short) 240);
        b.putShort(0x98, (short) 0x20b).putInt(0x98 + 128, 0x1000);
        int section = 0x98 + 240, root = 0x200;
        b.putInt(section + 12, 0x1000).putInt(section + 16, b.capacity() - root);
        b.putInt(section + 20, root);
        b.putShort(root + 14, (short) 1).putInt(root + 16, 10).putInt(root + 20, 0x80000040);
        int count = 0;
        for (int id = 0; id <= 432; id++) {
            if (!(dedicated && id <= 98 && id != 2)
                    && !(classic && id >= 255 && id <= 279) && !(v4 && id >= 401)) continue;
            int directory = 0x400 + count * 32, entry = 0x1600 + count * 16;
            int payload = 0x2400 + count * 32;
            int item = root + 0x50 + count * 8;
            if (id == 0) {
                b.putInt(item, 0x800003c0);
                b.putShort(root + 0x3c0, (short) 1).putChar(root + 0x3c2, '0');
            } else b.putInt(item, id);
            b.putInt(item + 4, 0x80000000 | directory);
            b.putShort(root + directory + 14, (short) 1);
            b.putInt(root + directory + 16, 1033).putInt(root + directory + 20, entry);
            b.putInt(root + entry, 0x1000 + payload).putInt(root + entry + 4, 32);
            b.putInt(root + payload, dedicated ? 0x07230203 : 0x43425844);
            b.putInt(root + payload + 24, 32);
            count++;
        }
        b.putShort(root + 0x4e, (short) count);
        return b.array();
    }

    private LsfgAsset install(byte[] data) throws Exception {
        return LsfgAsset.install(new ByteArrayInputStream(data), files.getRoot());
    }

    @Test public void detectsOptionalClassicResources() throws Exception {
        File steam = new File(files.getRoot(), LsfgAsset.V4.slot);
        assertNull(install(fixture(false, true, false)));
        assertSame(LsfgAsset.V4, install(fixture(true, false, false)));
        assertFalse(LsfgAsset.hasClassic(steam));
        assertSame(LsfgAsset.V4, install(fixture(true, true, false)));
        assertTrue(LsfgAsset.hasClassic(steam));
    }

    @Test public void malformedImportsPreserveBothFiles() throws Exception {
        byte[] steam = fixture(true, true, false);
        byte[] vk = fixture(false, false, true);
        assertSame(LsfgAsset.V4, install(steam));
        assertSame(LsfgAsset.V31, install(vk));
        byte[] damaged = steam.clone();
        damaged[0x200 + 0x2400 + 56 * 32] = 0;
        assertNull(install(damaged));
        assertNull(install(java.util.Arrays.copyOf(vk, 0x2700)));
        assertNull(install(new byte[0]));
        File dir = files.getRoot();
        assertArrayEquals(steam, Files.readAllBytes(new File(dir, LsfgAsset.V4.slot).toPath()));
        assertArrayEquals(vk, Files.readAllBytes(new File(dir, LsfgAsset.V31.slot).toPath()));
        assertEquals(2, dir.list().length);
    }
}
