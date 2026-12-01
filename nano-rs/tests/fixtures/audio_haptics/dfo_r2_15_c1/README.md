# DFO_R2_15_C1 golden fixture

This directory freezes the reference input and output for XStreaming's future
Native audio-haptics analyzer. It is test data only; no runtime code consumes it
until implementation step 2.

## Reference

- Repository: `/Users/lijiahao/Desktop/lijiahao/open-source/DfoVibration`
- Tag: `R2.15`
- Commit: `d2ca1cd9cd48f61b3cf73551a3b22d3635bff282`
- Export date: 2026-12-01
- Algorithm: current pure-DSP A+B+C pipeline. The retired YAMNet/MRX path is
  not part of this baseline.
- Dependency used by the reference exporter: `rustfft = 6.4.1`

`source-manifest.sha256` pins every Dfo source file used as algorithm truth.
`profile.json` freezes all public engine parameters instead of relying on the
order of Dfo's preset array.

## Fixture format

- `*.pcm.f32le`: interleaved stereo, little-endian IEEE-754 `f32`, 48 kHz.
- `*.golden.csv`: one row per 10 ms processing tick (480 stereo frames).
- Analyzer input is the arithmetic mean of the two channels, exactly matching
  Dfo's capture downmix.
- `pan_l` and `pan_r` use Dfo's per-tick stereo RMS formula and are passed to
  `Analyzer::set_pan`; `final_l/r` apply the same pan once more at Dfo's output
  boundary.
- The first process timestamp is 1010 ms. No wall-clock time is read.
- Floating values are exported with nine digits after the decimal point.

CSV columns:

```text
tick,now_ms,pan_l,pan_r,raw_l,raw_r,final_l,final_r,mode,
c_music,c_conf,c_music_state,c_beat_lock,c_event_state,c_active,c_degraded
```

`raw_l/r` are `Analyzer::process` outputs. `final_l/r` include the Dfo capture
layer's final stereo-pan multiplication and are the parity target before
XStreaming maps `[0,1]` to its existing GamepadManager scale.

## Cases

| Fixture | Duration | Purpose |
| --- | ---: | --- |
| `silence` | 0.6 s | zero output and quiet-state baseline |
| `bass_100hz` | 1.5 s | low-frequency/left-motor routing |
| `treble_3khz` | 1.5 s | high-frequency/right-motor routing |
| `steady_bgm` | 6 s | harmonic bed plus periodic 60 Hz kicks; MUSIC_LOCK and sustained suppression |
| `bgm_with_wideband_event` | 6 s | same BGM plus a deterministic wideband event at 4.0 s |
| `random_skill_sequence` | 6 s | irregular deterministic wideband bursts; must not music-lock |
| `track_change` | 8 s | 4 s of one tonal/beat pattern followed by another; unlock and reconvergence |
| `stereo_pan` | 1.5 s | left-only 100 Hz followed by right-only 3 kHz |

The noise generator is the fixed LCG in `reference_exporter.rs`; its initial
seed is `0xC0FFEE`.

Reference-export sanity observations:

- silence maximum final L/R is `0/0`;
- 100 Hz maximum final L/R is `0.531418502/0.071731552` (L/R `7.408434`);
- 3 kHz maximum final L/R is `0.177249074/0.494590461` (R/L `2.790370`);
- steady BGM enters `MUSIC_LOCK` at tick 111 / 2120 ms timestamp;
- the wideband event raises final L from a preceding-window maximum
  `0.119997911` to `0.234957904` while the music lock remains established;
- the random skill sequence has zero `MUSIC_LOCK` ticks;
- track change leaves the old lock at tick 415 and locks the new pattern at
  tick 597.

## Regeneration

`reference_exporter.rs` is intentionally kept beside the vectors. To regenerate:

1. Check out the exact Dfo commit above and verify `source-manifest.sha256`.
2. Create a temporary Cargo binary depending on that checkout as package
   `sorahk` and use `reference_exporter.rs` as `main.rs`.
3. Run the binary with an empty output directory as its first argument.
4. Compare every file with `checksums.sha256`; do not overwrite this baseline
   merely because a newer Dfo version differs. A new upstream version requires
   a new compatibility profile and fixture directory.

The original Dfo crate is Windows-oriented. For the 2026-12-01 export, the four
algorithm modules were copied byte-for-byte into a temporary minimal crate; the
only stub was `AudioHapState`, which is not read because the exporter constructs
`EngineParams` directly. No algorithm file was edited.

## Parity rule for step 2

For the same PCM, parameters and timestamps:

- each numeric CSV field must have absolute error `<= 1e-6`;
- `mode`, state and boolean fields must match exactly;
- `round(clamp(final_l/r, 0, 1) * 100)` must match exactly.

