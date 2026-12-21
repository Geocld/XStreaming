package com.xstreaming.framegen;

import org.junit.Test;
import static org.junit.Assert.assertEquals;

public class DecodedTimeTest {
    @Test public void reorderedBuffersAndStreamLifetime() {
        Object a = new String("a"), b = new String("a");
        DecodedTime.record(a, 10);
        DecodedTime.attach();
        try {
            assertEquals(0, DecodedTime.resolve(a, 0));
            DecodedTime.record(a, 11);
            DecodedTime.record(b, 12);
            assertEquals(11, DecodedTime.resolve(a, 0));
            assertEquals(12, DecodedTime.resolve(b, 0));
            assertEquals(13, DecodedTime.resolve(a, 13));
            assertEquals(0, DecodedTime.resolve(new Object(), 0));
            DecodedTime.record(a, 14);
            assertEquals(14, DecodedTime.resolve(a, 0));
        } finally {
            DecodedTime.detach();
        }
        assertEquals(0, DecodedTime.resolve(a, 0));
    }
}
