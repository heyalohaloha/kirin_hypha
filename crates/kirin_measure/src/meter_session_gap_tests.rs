use super::*;
#[test]
fn nonfinite_gap_requires_fresh_windows_but_preserves_session_maxima() {
    for rate in [44100, 48000, 88200, 96000, 176400, 192000] {
        let aperture = |amplitude: f64| {
            (0..rate / 10)
                .flat_map(|i| {
                    [amplitude
                        * (std::f64::consts::TAU * 997. * f64::from(i) / f64::from(rate)).sin();
                        2]
                })
                .collect::<Vec<_>>()
        };
        let loud = aperture(0.25);
        let quiet = aperture(0.0625);
        for host_block in [32usize, 512, 2048] {
            let mut meter = MeterSession::new(rate, ChannelLayout::stereo()).unwrap();
            for _ in 0..40 {
                for c in loud.chunks(host_block * 2) {
                    assert!(meter.push_active(c));
                }
            }
            let mut expected = ebur128::EbuR128::new(
                2,
                rate,
                ebur128::Mode::I | ebur128::Mode::LRA | ebur128::Mode::TRUE_PEAK,
            )
            .unwrap();
            expected
                .set_channel_map(&ChannelLayout::stereo().loudness_map())
                .unwrap();
            for _ in 0..40 {
                expected.add_frames_f64(&loud).unwrap();
            }
            expected.cut_preserving_measurements();
            let prior = meter.snapshot();
            assert!(prior.current.lufs_s.is_some());
            let mut bad = quiet[..(host_block * 2).min(quiet.len())].to_vec();
            bad[13] = f64::NAN;
            assert!(!meter.push_active(&bad));
            assert_eq!(meter.snapshot().active_frames, prior.active_frames);
            for n in 1..=30 {
                for c in quiet.chunks(host_block * 2) {
                    assert!(meter.push_active(c));
                }
                expected.add_frames_f64(&quiet).unwrap();
                let x = meter.snapshot();
                assert!(
                    (x.summary.lufs_i.unwrap() - expected.loudness_global().unwrap()).abs() < 1e-8
                );
                assert!((x.summary.lra.unwrap() - expected.loudness_range().unwrap()).abs() < 1e-8);
                assert_eq!(x.current.lufs_m.is_some(), n >= 4, "{rate} {n} M");
                assert_eq!(x.current.lufs_s.is_some(), n >= 30, "{rate} {n} S");
                assert_eq!(x.current.psr.is_some(), n >= 30, "{rate} {n} PSR");
                assert!(x.summary.lufs_i.is_some());
                assert!(x.maximum.true_peak.unwrap() >= prior.maximum.true_peak.unwrap());
            }
        }
    }
}
#[test]
fn exact_position_jump_keeps_audio_windows_but_retires_position_evidence() {
    let mut meter = MeterSession::new(SR, ChannelLayout::stereo()).unwrap();
    assert!(meter.push_active_at(&stereo_sine(4.0, 0.25), project_clock(0, 1)));
    let old = meter.snapshot();
    assert!(old.current.lufs_s.is_some());
    assert!(meter.push_active_at(
        &stereo_sine(0.1, 0.0625),
        project_clock(4 * i64::from(SR) + 1, 1)
    ));
    let fresh = meter.snapshot();
    assert!(fresh.current.lufs_m.is_some());
    assert!(fresh.current.lufs_s.is_some());
    assert!(fresh.current.psr.is_some());
    assert!(fresh.continuous_observed_frames < 3 * u64::from(SR));
    assert!(fresh.summary.lufs_i.is_some());
    assert!(fresh.maximum.true_peak.unwrap() >= old.maximum.true_peak.unwrap());
}
#[test]
fn partial_valid_prefix_is_counted_once_before_nonfinite_gap() {
    let mut meter = MeterSession::new(SR, ChannelLayout::stereo()).unwrap();
    assert!(meter.push_active(&stereo_sine(1.0, 0.25)));
    assert!(meter.push_active(&[0.1; 26]));
    let accepted = meter.snapshot().active_frames;
    assert!(!meter.push_active(&[f64::NAN, 0.]));
    let snapshot = meter.snapshot_v2();
    assert_eq!(snapshot.session.active_frames, accepted);
    assert_eq!(snapshot.processed_frames, accepted);
    assert_eq!(snapshot.pending_frames, 0);
    assert!(meter.push_active(&stereo_sine(0.1, 0.125)));
    assert_eq!(
        meter.snapshot().active_frames,
        accepted + u64::from(SR / 10)
    );
}
