package com.xstreaming;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import org.junit.Test;

public class RumbleMixerTest {
    @Test
    public void hostAndAudioUsePerChannelMaxAndKeepHostTriggers() {
        RumbleMixer mixer = new RumbleMixer();
        mixer.updateHost(1_000L, 200, 70, 20, 30, 40, 2);
        RumbleMixer.Output output = mixer.updateAudio(1_010L, 50, 80, 4);

        assertEquals(30, output.durationMs);
        assertEquals(70, output.low);
        assertEquals(80, output.high);
        assertEquals(30, output.leftTrigger);
        assertEquals(40, output.rightTrigger);
        assertEquals(4, output.intensity);
    }

    @Test
    public void clearingAudioKeepsUnexpiredHostContribution() {
        RumbleMixer mixer = new RumbleMixer();
        mixer.updateHost(1_000L, 200, 60, 40, 20, 10, 3);
        mixer.updateAudio(1_010L, 80, 30, 5);
        RumbleMixer.Output output = mixer.clearAudio(1_050L);

        assertFalse(output.isZero());
        assertEquals(150, output.durationMs);
        assertEquals(60, output.low);
        assertEquals(40, output.high);
        assertEquals(20, output.leftTrigger);
        assertEquals(10, output.rightTrigger);
        assertEquals(3, output.intensity);
    }

    @Test
    public void clearingHostKeepsAudioAndAudioExpiresFailOpen() {
        RumbleMixer mixer = new RumbleMixer();
        mixer.updateHost(1_000L, 200, 60, 40, 20, 10, 3);
        mixer.updateAudio(1_010L, 80, 30, 5);
        RumbleMixer.Output audioOnly = mixer.updateHost(1_020L, 0, 0, 0, 0, 0, 3);

        assertFalse(audioOnly.isZero());
        assertEquals(80, audioOnly.low);
        assertEquals(30, audioOnly.high);
        assertEquals(0, audioOnly.leftTrigger);
        assertEquals(0, audioOnly.rightTrigger);

        RumbleMixer.Output expired = mixer.clearAudio(1_061L);
        assertTrue(expired.isZero());
    }

    @Test
    public void expiredHostIsNotResurrectedByAudioClear() {
        RumbleMixer mixer = new RumbleMixer();
        mixer.updateHost(1_000L, 30, 60, 40, 0, 0, 3);
        mixer.updateAudio(1_010L, 80, 30, 3);
        RumbleMixer.Output output = mixer.clearAudio(1_040L);
        assertTrue(output.isZero());
    }
}
