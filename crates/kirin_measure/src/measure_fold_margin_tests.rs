use super::*;
#[test]
fn fold_middle_period_is_bit_identical_and_legacy_shape_is_distinct() {
    let period: Vec<f32> = (0..FFT_FRAMES).map(|i| (i as f32 * 0.001).sin()).collect();
    for rate in [44100, 48000, 88200, 96000, 176400, 192000] {
        let (lead, tail) = margins(rate).unwrap();
        let mut body = Vec::new();
        for _ in 0..DWELLS {
            append_period(&mut body, &period, rate).unwrap();
        }
        let dwell = dwell_frames(rate).unwrap();
        assert_eq!(body.len(), DWELLS * dwell);
        assert!(body.len() <= 8 * rate as usize);
        for slot in 0..DWELLS {
            let w = read_window(rate, slot).unwrap();
            assert_eq!(&body[w.clone()], period.as_slice());
            assert_eq!(w.start - slot * dwell, lead);
            assert_eq!((slot + 1) * dwell - w.end, tail);
            assert_eq!(body[w.start - 1], period[FFT_FRAMES - 1]);
            assert_eq!(body[w.end], period[0]);
        }
        assert_eq!(
            method(rate, FFT_FRAMES * DWELLS),
            Some(ReadMethod::LegacyNoMargins)
        );
        assert_eq!(method(rate, body.len()), Some(ReadMethod::SettledMargins));
    }
}
