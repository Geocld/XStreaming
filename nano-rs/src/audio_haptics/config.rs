//! Frozen XStreaming compatibility profile for DfoVibration R2.15.

use super::mapping::EngineParams;

pub const DFO_R2_15_C1: &str = "DFO_R2_15_C1";
pub const DFO_R2_15_COMMIT: &str = "d2ca1cd9cd48f61b3cf73551a3b22d3635bff282";

pub const AUDIO_ALGO_A: u8 = 0;
pub const AUDIO_ALGO_B: u8 = 1;
pub const AUDIO_ALGO_C: u8 = 2;

/// Resolve the legacy A/B switch and the explicit A/B/C mode exactly as R2.15.
pub fn resolve_algorithm_mode(mode: Option<&str>, smart_enabled: bool) -> u8 {
    match mode {
        Some(value) if value.eq_ignore_ascii_case("a") => AUDIO_ALGO_A,
        Some(value) if value.eq_ignore_ascii_case("b") => AUDIO_ALGO_B,
        Some(value) if value.eq_ignore_ascii_case("c") => AUDIO_ALGO_C,
        Some(_) => AUDIO_ALGO_B,
        None if smart_enabled => AUDIO_ALGO_B,
        None => AUDIO_ALGO_A,
    }
}

/// Convert XStreaming's existing 10..=100 audio-rumble threshold to Dfo's
/// int16 RMS calibration domain. Device testing raised the compatibility
/// default to `20 -> 500` to reduce low-level false triggers while retaining
/// the original 10 and 100 endpoints.
pub fn legacy_threshold_to_mask(value: u32) -> u32 {
    let value = value.clamp(10, 100);
    if value <= 20 {
        180 + 32 * (value - 10)
    } else {
        500 + (value - 20) * 700 / 80
    }
}

/// Freeze Dfo's named "游戏强劲" base preset with its B+C settings.
///
/// The threshold is the only value supplied by XStreaming's existing audio
/// settings. `rumble_intensity` remains an output-driver concern and must not
/// be multiplied into this DSP profile.
pub fn dfo_r2_15_c1(mask_threshold: u32) -> EngineParams {
    EngineParams {
        master: 67,
        low: 100,
        high: 100,
        punch_pct: 82,
        mask_threshold: mask_threshold.clamp(0, 1200),
        adaptive_threshold: true,
        auto_profile: true,
        music_mask_pct: 60,
        quiet_mask: true,
        rhythm_pct: 66,
        texture_pct: 20,
        attack_pct: 75,
        release_pct: 10,
        dead_zone_pct: 4,
        map_max: 6000,
        dual_motor: true,
        vocal_only: false,
        bass_high_hz: 750,
        vocal_low_hz: 600,
        vocal_high_hz: 4200,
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

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn legacy_threshold_mapping_preserves_all_anchors() {
        assert_eq!(legacy_threshold_to_mask(0), 180);
        assert_eq!(legacy_threshold_to_mask(10), 180);
        assert_eq!(legacy_threshold_to_mask(20), 500);
        assert_eq!(legacy_threshold_to_mask(100), 1200);
        assert_eq!(legacy_threshold_to_mask(101), 1200);
        for value in 10..100 {
            assert!(
                legacy_threshold_to_mask(value) < legacy_threshold_to_mask(value + 1),
                "mapping must be strictly increasing at {value}"
            );
        }
    }

    #[test]
    fn frozen_profile_matches_step_one_manifest() {
        let profile = dfo_r2_15_c1(400);
        assert_eq!(DFO_R2_15_C1, "DFO_R2_15_C1");
        assert_eq!(profile.master, 67);
        assert_eq!(profile.low, 100);
        assert_eq!(profile.high, 100);
        assert_eq!(profile.punch_pct, 82);
        assert_eq!(profile.mask_threshold, 400);
        assert!(profile.adaptive_threshold);
        assert!(profile.auto_profile);
        assert_eq!(profile.music_mask_pct, 60);
        assert!(profile.quiet_mask);
        assert_eq!(profile.rhythm_pct, 66);
        assert_eq!(profile.texture_pct, 20);
        assert_eq!(profile.attack_pct, 75);
        assert_eq!(profile.release_pct, 10);
        assert_eq!(profile.dead_zone_pct, 4);
        assert_eq!(profile.map_max, 6000);
        assert!(profile.dual_motor);
        assert!(!profile.vocal_only);
        assert_eq!(profile.bass_high_hz, 750);
        assert_eq!(profile.vocal_low_hz, 600);
        assert_eq!(profile.vocal_high_hz, 4200);
        assert_eq!(profile.calibrate_until_ms, 0);
        assert!(profile.smart_enabled);
        assert_eq!(profile.smart_strength, 70);
        assert_eq!(profile.smart_duration, 70);
        assert_eq!(profile.algorithm_mode, AUDIO_ALGO_C);
        assert_eq!(profile.c_upgrade, 70);
        assert_eq!(profile.c_sustain_suppress, 90);
        assert!(profile.c_bgm_filter);
    }

    #[test]
    fn resolve_mode_matches_r2_15_compatibility_rules() {
        assert_eq!(resolve_algorithm_mode(None, false), AUDIO_ALGO_A);
        assert_eq!(resolve_algorithm_mode(None, true), AUDIO_ALGO_B);
        assert_eq!(resolve_algorithm_mode(Some("a"), true), AUDIO_ALGO_A);
        assert_eq!(resolve_algorithm_mode(Some("b"), false), AUDIO_ALGO_B);
        assert_eq!(resolve_algorithm_mode(Some("C"), false), AUDIO_ALGO_C);
        assert_eq!(resolve_algorithm_mode(Some("invalid"), true), AUDIO_ALGO_B);
    }
}
