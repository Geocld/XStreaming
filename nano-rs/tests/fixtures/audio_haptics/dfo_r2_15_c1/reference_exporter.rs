//! Golden-vector exporter for XStreaming's DFO_R2_15_C1 compatibility profile.
//!
//! Reference implementation: DfoVibration R2.15 at commit
//! d2ca1cd9cd48f61b3cf73551a3b22d3635bff282. This file is fixture tooling,
//! not application code. Build it against that exact `sorahk` source tree.

use sorahk::audio_haptics::dsp::{Analyzer, FrameOut};
use sorahk::audio_haptics::mapping::{preset_by_name, EngineParams, Preset};
use sorahk::state::audio_state::AUDIO_ALGO_C;
use std::f32::consts::PI;
use std::fs::{self, File};
use std::io::{BufWriter, Write};
use std::path::Path;

const RATE: usize = 48_000;
const TICK_FRAMES: usize = 480;

#[derive(Clone, Copy)]
struct Stereo {
    l: f32,
    r: f32,
}

fn params(p: &Preset) -> EngineParams {
    EngineParams {
        master: p.master_gain_pct,
        low: p.low_gain_pct,
        high: p.high_gain_pct,
        punch_pct: p.punch_pct,
        mask_threshold: p.mask_threshold,
        adaptive_threshold: p.adaptive_threshold,
        auto_profile: p.auto_profile,
        music_mask_pct: p.music_mask_pct,
        quiet_mask: p.quiet_mask,
        rhythm_pct: p.rhythm_pct,
        texture_pct: p.texture_pct,
        attack_pct: p.attack_pct,
        release_pct: p.release_pct,
        dead_zone_pct: p.dead_zone_pct,
        map_max: p.map_max,
        dual_motor: p.dual_motor,
        vocal_only: p.vocal_only,
        bass_high_hz: p.bass_high_hz,
        vocal_low_hz: p.vocal_low_hz,
        vocal_high_hz: p.vocal_high_hz,
        calibrate_until_ms: 0,
        smart_enabled: true,
        smart_strength: 70,
        smart_duration: 70,
        algorithm_mode: AUDIO_ALGO_C,
        c_upgrade: 70,
        c_sustain_suppress: 90,
        c_bgm_filter: true,
    }
}

fn sine(freq: f32, amp: f32, t: f32) -> f32 {
    amp * (2.0 * PI * freq * t).sin()
}

fn noise_sample(state: &mut u64) -> f32 {
    *state = state
        .wrapping_mul(6_364_136_223_846_793_005)
        .wrapping_add(1_442_695_040_888_963_407);
    ((*state >> 33) as f32 / u32::MAX as f32 - 0.5) * 2.0
}

fn kick(t: f32, period: f32, amp: f32) -> f32 {
    let phase = t % period;
    if phase < 0.12 {
        amp * (-phase / 0.04).exp() * (2.0 * PI * 60.0 * phase).sin()
    } else {
        0.0
    }
}

fn make_fixture(name: &str) -> Vec<Stereo> {
    let seconds = match name {
        "silence" => 0.6,
        "bass_100hz" | "treble_3khz" | "stereo_pan" => 1.5,
        "steady_bgm" | "bgm_with_wideband_event" | "random_skill_sequence" => 6.0,
        "track_change" => 8.0,
        _ => unreachable!(),
    };
    let count = (seconds * RATE as f32) as usize;
    let mut rng = 0xC0FFEE_u64;
    let random_events = [0.47_f32, 1.31, 2.18, 3.66, 4.29, 5.41];
    let mut out = Vec::with_capacity(count);
    for i in 0..count {
        let t = i as f32 / RATE as f32;
        let frame = match name {
            "silence" => Stereo { l: 0.0, r: 0.0 },
            "bass_100hz" => {
                let s = sine(100.0, 0.30, t);
                Stereo { l: s, r: s }
            }
            "treble_3khz" => {
                let s = sine(3000.0, 0.25, t);
                Stereo { l: s, r: s }
            }
            "steady_bgm" => {
                let s = sine(220.0, 0.12, t)
                    + sine(329.6, 0.08, t)
                    + kick(t, 0.5, 0.20);
                Stereo { l: s, r: s }
            }
            "bgm_with_wideband_event" => {
                let mut s = sine(220.0, 0.12, t)
                    + sine(329.6, 0.08, t)
                    + kick(t, 0.5, 0.20);
                let n = noise_sample(&mut rng);
                if (t - 4.0).abs() < 0.02 {
                    s += n * 0.55 * (1.0 - (t - 4.0).abs() / 0.02);
                }
                Stereo { l: s, r: s }
            }
            "random_skill_sequence" => {
                let n = noise_sample(&mut rng);
                let mut s = 0.0;
                for &at in &random_events {
                    let dt = t - at;
                    if (0.0..0.035).contains(&dt) {
                        s += n * 0.55 * (-dt / 0.012).exp();
                    }
                }
                Stereo { l: s, r: s }
            }
            "track_change" => {
                let s = if t < 4.0 {
                    sine(220.0, 0.12, t) + sine(329.6, 0.08, t) + kick(t, 0.5, 0.20)
                } else {
                    sine(609.0, 0.12, t) + sine(890.0, 0.08, t) + kick(t - 4.0, 0.4, 0.20)
                };
                Stereo { l: s, r: s }
            }
            "stereo_pan" => {
                if t < 0.75 {
                    Stereo { l: sine(100.0, 0.30, t), r: 0.0 }
                } else {
                    Stereo { l: 0.0, r: sine(3000.0, 0.25, t) }
                }
            }
            _ => unreachable!(),
        };
        out.push(frame);
    }
    out
}

fn pan(chunk: &[Stereo]) -> (f32, f32) {
    let n = chunk.len().max(1) as f32;
    let l = (chunk.iter().map(|s| s.l * s.l).sum::<f32>() / n).sqrt();
    let r = (chunk.iter().map(|s| s.r * s.r).sum::<f32>() / n).sqrt();
    let sum = l + r;
    if sum > 1e-6 {
        ((2.0 * l / sum).clamp(0.6, 1.4), (2.0 * r / sum).clamp(0.6, 1.4))
    } else {
        (1.0, 1.0)
    }
}

fn write_row(
    writer: &mut BufWriter<File>,
    tick: usize,
    now_ms: u64,
    pan: (f32, f32),
    out: &FrameOut,
) -> std::io::Result<()> {
    let final_l = (out.level_l * pan.0).clamp(0.0, 1.0);
    let final_r = (out.level_r * pan.1).clamp(0.0, 1.0);
    writeln!(
        writer,
        "{tick},{now_ms},{:.9},{:.9},{:.9},{:.9},{:.9},{:.9},{},{:.9},{:.9},{},{},{},{},{}",
        pan.0,
        pan.1,
        out.level_l,
        out.level_r,
        final_l,
        final_r,
        out.mode,
        out.c_music,
        out.c_conf,
        out.c_music_state,
        u8::from(out.c_beat_lock),
        out.c_event_state,
        u8::from(out.c_active),
        u8::from(out.c_degraded),
    )
}

fn export_fixture(root: &Path, name: &str, params: &EngineParams) -> std::io::Result<()> {
    let samples = make_fixture(name);
    let mut pcm = BufWriter::new(File::create(root.join(format!("{name}.pcm.f32le")))?);
    for s in &samples {
        pcm.write_all(&s.l.to_le_bytes())?;
        pcm.write_all(&s.r.to_le_bytes())?;
    }
    pcm.flush()?;

    let mut csv = BufWriter::new(File::create(root.join(format!("{name}.golden.csv")))?);
    writeln!(csv, "tick,now_ms,pan_l,pan_r,raw_l,raw_r,final_l,final_r,mode,c_music,c_conf,c_music_state,c_beat_lock,c_event_state,c_active,c_degraded")?;
    let mut analyzer = Analyzer::new(RATE as f32);
    let mut now_ms = 1000_u64;
    for (tick, chunk) in samples.chunks(TICK_FRAMES).enumerate() {
        let pan = pan(chunk);
        analyzer.set_pan(pan.0, pan.1);
        for sample in chunk {
            analyzer.push((sample.l + sample.r) * 0.5);
        }
        now_ms += 10;
        let out = analyzer.process(now_ms, params);
        write_row(&mut csv, tick, now_ms, pan, &out)?;
    }
    csv.flush()
}

fn main() -> std::io::Result<()> {
    let output_arg = std::env::args().nth(1).unwrap_or_else(|| ".".to_owned());
    let root = Path::new(&output_arg);
    fs::create_dir_all(root)?;
    let preset = preset_by_name("游戏强劲").expect("R2.15 game preset must exist");
    let params = params(preset);
    for name in [
        "silence",
        "bass_100hz",
        "treble_3khz",
        "steady_bgm",
        "bgm_with_wideband_event",
        "random_skill_sequence",
        "track_change",
        "stereo_pan",
    ] {
        export_fixture(root, name, &params)?;
    }
    Ok(())
}
