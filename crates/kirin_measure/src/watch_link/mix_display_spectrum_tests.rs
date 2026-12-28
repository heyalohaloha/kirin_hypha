use super::*;

#[test]
fn watch_mix_display_spectrum_does_not_export_partial_or_nonfinite_pairs() {
    use crate::channel_layout::ChannelLayout;
    use crate::SpectrumRuntime;
    use std::time::Instant;
    let runtime = SpectrumRuntime::new(48_000, ChannelLayout::stereo());
    assert!(runtime.set_mid_side_enabled(true));
    let now = Instant::now();
    runtime.seed_watch_spectrum_for_test(now);
    let (_, _, frames) = runtime.try_watch_spectrum(now, true).unwrap();
    let mut frames = frames.unwrap();
    assert!(Spectrum::from_frames(&frames).is_some());
    frames.side.as_mut().unwrap().scope = SpectrumScope::Low;
    assert!(Spectrum::from_frames(&frames).is_none());
    let (_, _, frames) = runtime.try_watch_spectrum(now, true).unwrap();
    let mut frames = frames.unwrap();
    frames.primary.dbfs[0] = f32::NAN;
    assert!(Spectrum::from_frames(&frames).is_none());
    frames.primary.dbfs[0] = f32::INFINITY;
    assert!(Spectrum::from_frames(&frames).is_none());
}

#[test]
fn n1800_watch_range_does_not_turn_hot_bands_into_seven_point_five() {
    fn first_byte(s: &str) -> u8 {
        let alphabet = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        let b = s.as_bytes();
        let x = alphabet.iter().position(|&c| c == b[0]).unwrap() as u8;
        let y = alphabet.iter().position(|&c| c == b[1]).unwrap() as u8;
        (x << 2) | (y >> 4)
    }
    let mut p = [-96f32; SPECTRUM_BAND_COUNT];
    let mut q = [-40f32; SPECTRUM_BAND_COUNT];
    let old = Spectrum::from_reference_bands(48000, 1, 4, &p, &q).unwrap();
    assert_eq!(old.step_db, 0.5);
    assert_eq!(first_byte(&old.bands), 48);
    p[0] = 21.051956;
    q[0] = 24.;
    let hot = Spectrum::from_reference_bands(48000, 1, 4, &p, &q).unwrap();
    assert!(hot.step_db > 0.5);
    for (raw, code) in [
        (p[0], first_byte(&hot.bands)),
        (q[0], first_byte(hot.bands_side.as_ref().unwrap())),
    ] {
        let dec = hot.floor_db + f32::from(code) * hot.step_db;
        assert!((dec - raw).abs() <= hot.step_db * 0.5 + 1e-4);
    }
}

#[test]
fn n1800_watch_new_reader_range_and_unrepresentable_boundary() {
    let mut p = [-96f32; SPECTRUM_BAND_COUNT];
    let mut q = [-40f32; SPECTRUM_BAND_COUNT];
    for (level, step) in [(7.5, 0.5), (7.501, 0.51), (135.0, 1.0)] {
        p[0] = level;
        let x = Spectrum::from_reference_bands(48000, 1, 4, &p, &q).unwrap();
        assert_eq!(x.step_db, step);
        assert_eq!(x.floor_db, -120.);
    }
    q[0] = 135.001;
    assert!(Spectrum::from_reference_bands(48000, 1, 4, &p, &q).is_none());
    p[0] = 24.;
    q[0] = f32::INFINITY;
    assert!(Spectrum::from_reference_bands(48000, 1, 4, &p, &q).is_none());
}
