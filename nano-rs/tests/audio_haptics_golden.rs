use nano_rs::audio_haptics::{dfo_r2_15_c1, Analyzer};
use std::fs;
use std::path::{Path, PathBuf};

const FRAMES_PER_TICK: usize = 480;
const BYTES_PER_STEREO_FRAME: usize = 8;
const FLOAT_TOLERANCE: f32 = 1e-6;

fn fixture_root() -> PathBuf {
    Path::new(env!("CARGO_MANIFEST_DIR")).join("tests/fixtures/audio_haptics/dfo_r2_15_c1")
}

fn decode_f32(bytes: &[u8]) -> f32 {
    f32::from_le_bytes(bytes.try_into().expect("four-byte f32 sample"))
}

fn stereo_pan(chunk: &[u8]) -> (f32, f32) {
    let mut left_sq = 0.0_f32;
    let mut right_sq = 0.0_f32;
    let mut frames = 0_usize;
    for frame in chunk.chunks_exact(BYTES_PER_STEREO_FRAME) {
        let left = decode_f32(&frame[0..4]);
        let right = decode_f32(&frame[4..8]);
        left_sq += left * left;
        right_sq += right * right;
        frames += 1;
    }
    let count = frames.max(1) as f32;
    let left = (left_sq / count).sqrt();
    let right = (right_sq / count).sqrt();
    let sum = left + right;
    if sum > 1e-6 {
        (
            (2.0 * left / sum).clamp(0.6, 1.4),
            (2.0 * right / sum).clamp(0.6, 1.4),
        )
    } else {
        (1.0, 1.0)
    }
}

fn assert_close(case: &str, tick: usize, field: &str, actual: f32, expected: f32) -> f32 {
    let delta = (actual - expected).abs();
    assert!(
        delta <= FLOAT_TOLERANCE,
        "{case} tick {tick} {field}: actual={actual:.9} expected={expected:.9} delta={delta:.9}"
    );
    delta
}

fn check_case(case: &str) -> f32 {
    let root = fixture_root();
    let pcm = fs::read(root.join(format!("{case}.pcm.f32le"))).expect("fixture PCM");
    let golden =
        fs::read_to_string(root.join(format!("{case}.golden.csv"))).expect("fixture golden CSV");
    let rows: Vec<&str> = golden.lines().skip(1).collect();
    let tick_bytes = FRAMES_PER_TICK * BYTES_PER_STEREO_FRAME;
    assert_eq!(pcm.len() % tick_bytes, 0, "{case} PCM tick alignment");
    assert_eq!(pcm.len() / tick_bytes, rows.len(), "{case} tick count");

    let mut analyzer = Analyzer::new(48_000.0);
    let profile = dfo_r2_15_c1(400);
    let mut max_abs_error = 0.0_f32;
    for (tick, (chunk, row)) in pcm.chunks_exact(tick_bytes).zip(rows).enumerate() {
        let columns: Vec<&str> = row.split(',').collect();
        assert_eq!(columns.len(), 16, "{case} tick {tick} CSV width");
        assert_eq!(columns[0].parse::<usize>().unwrap(), tick);
        let now_ms = 1000 + (tick as u64 + 1) * 10;
        assert_eq!(columns[1].parse::<u64>().unwrap(), now_ms);

        let pan = stereo_pan(chunk);
        analyzer.set_pan(pan.0, pan.1);
        for frame in chunk.chunks_exact(BYTES_PER_STEREO_FRAME) {
            let left = decode_f32(&frame[0..4]);
            let right = decode_f32(&frame[4..8]);
            analyzer.push((left + right) * 0.5);
        }
        let output = analyzer.process(now_ms, &profile);
        let final_l = (output.level_l * pan.0).clamp(0.0, 1.0);
        let final_r = (output.level_r * pan.1).clamp(0.0, 1.0);

        max_abs_error = max_abs_error.max(assert_close(
            case,
            tick,
            "pan_l",
            pan.0,
            columns[2].parse().unwrap(),
        ));
        max_abs_error = max_abs_error.max(assert_close(
            case,
            tick,
            "pan_r",
            pan.1,
            columns[3].parse().unwrap(),
        ));
        max_abs_error = max_abs_error.max(assert_close(
            case,
            tick,
            "raw_l",
            output.level_l,
            columns[4].parse().unwrap(),
        ));
        max_abs_error = max_abs_error.max(assert_close(
            case,
            tick,
            "raw_r",
            output.level_r,
            columns[5].parse().unwrap(),
        ));
        max_abs_error = max_abs_error.max(assert_close(
            case,
            tick,
            "final_l",
            final_l,
            columns[6].parse().unwrap(),
        ));
        max_abs_error = max_abs_error.max(assert_close(
            case,
            tick,
            "final_r",
            final_r,
            columns[7].parse().unwrap(),
        ));
        assert_eq!(output.mode, columns[8].parse::<u8>().unwrap());
        max_abs_error = max_abs_error.max(assert_close(
            case,
            tick,
            "c_music",
            output.c_music,
            columns[9].parse().unwrap(),
        ));
        max_abs_error = max_abs_error.max(assert_close(
            case,
            tick,
            "c_conf",
            output.c_conf,
            columns[10].parse().unwrap(),
        ));
        assert_eq!(output.c_music_state, columns[11].parse::<u8>().unwrap());
        assert_eq!(
            u8::from(output.c_beat_lock),
            columns[12].parse::<u8>().unwrap()
        );
        assert_eq!(output.c_event_state, columns[13].parse::<u8>().unwrap());
        assert_eq!(
            u8::from(output.c_active),
            columns[14].parse::<u8>().unwrap()
        );
        assert_eq!(
            u8::from(output.c_degraded),
            columns[15].parse::<u8>().unwrap()
        );
        assert_eq!(
            (final_l * 100.0).round() as u32,
            (columns[6].parse::<f32>().unwrap() * 100.0).round() as u32,
            "{case} tick {tick} quantized left"
        );
        assert_eq!(
            (final_r * 100.0).round() as u32,
            (columns[7].parse::<f32>().unwrap() * 100.0).round() as u32,
            "{case} tick {tick} quantized right"
        );
    }
    eprintln!("[DFO PARITY] {case}: max_abs_error={max_abs_error:.9}, quantized_mismatches=0");
    max_abs_error
}

#[test]
fn analyzer_matches_dfo_r2_15_c1_golden_vectors() {
    let mut max_abs_error = 0.0_f32;
    for case in [
        "silence",
        "bass_100hz",
        "treble_3khz",
        "steady_bgm",
        "bgm_with_wideband_event",
        "random_skill_sequence",
        "track_change",
        "stereo_pan",
    ] {
        max_abs_error = max_abs_error.max(check_case(case));
    }
    eprintln!(
        "[DFO PARITY] all fixtures: max_abs_error={max_abs_error:.9}, tolerance={FLOAT_TOLERANCE:.9}"
    );
}
