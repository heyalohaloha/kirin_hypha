use super::*;
#[test]
fn fixed_take_requires_three_full_windows_and_tail_at_every_rate() {
    for fs in [44100., 48000., 88200., 96000., 176400., 192000.] {
        let hz = (1000_f64 * 65536. / fs).round() * fs / 65536.;
        let x = (0..65536)
            .map(|i| {
                let p = 2. * std::f64::consts::PI * hz * i as f64 / fs;
                0.5 * p.sin() + 0.005 * (2. * p).sin()
            })
            .collect::<Vec<_>>();
        let result = three_windows(&x, fs, hz);
        // With the lead guard, 65536 samples at 96 kHz (0.68 s) no longer hold
        // the three windows.
        if fs >= 96000. {
            assert!(result.is_none());
            continue;
        }
        let r = result.unwrap();
        for q in r {
            assert!((q.thd_db.unwrap() + 40.).abs() < 1e-5);
        }
    }
}
#[test]
fn too_short_is_not_a_numeric_value() {
    assert!(three_windows(&vec![0.1; 1000], 192000., 1000.).is_none());
}

#[test]
fn steps_inside_noise_or_rounding_have_no_direction() {
    let h = 0.15;
    // Rounding: an exact tone differs in the last digits only.
    assert!(!uncertainty([0., 2e-12, 6e-12], [0.; 3], h));
    // Noise of 1e-5 dB with a second step that happens to be the larger one.
    assert!(!uncertainty([0., 1e-5, 3e-5], [1e-5; 3], h));
    // Below the reading floor of 1e-3 dB, steps have no direction even with sigma 0.
    assert!(!uncertainty([0., 1e-5, 3e-5], [1e-9; 3], h));
    // Above the floor and far above the noise, a growing step is not settled.
    assert!(uncertainty([0., 2e-3, 6e-3], [1e-9; 3], h));
    // One step above the floor after a flat one is starting to move.
    assert!(uncertainty([0., 0., 4e-3], [1e-9; 3], h));
    // A straight motion above the floor is not settled either.
    assert!(uncertainty([0., 2e-3, 4e-3], [0.; 3], h));
    // Noise too large for the 0.1 dB line is never called settled.
    assert!(uncertainty([0.; 3], [1e-3; 3], h));
}

#[test]
fn iterative_and_dense_agree_on_same_capture_before_threshold() {
    for fs in [44100., 48000., 88200., 96000., 176400., 192000.] {
        for order in [96, 112, 127, 128] {
            let hz = fs / (2. * (order as f64 + 0.5));
            let n = (fs * 0.15) as usize;
            let angle = std::f64::consts::TAU * hz / fs;
            let input = (0..n)
                .map(|i| {
                    let p = angle * i as f64;
                    0.3 * p.cos()
                        + (2..=10)
                            .map(|k| 0.001 / (k as f64) * (p * k as f64 + 0.21).sin())
                            .sum::<f64>()
                })
                .collect::<Vec<_>>();
            let (dense, db) = fit_details(&input, fs, hz).unwrap();
            let high = super::super::harmonic_ls_operator::fit(&input, order, angle).unwrap();
            let iterative = summarize(
                &high.coefficients,
                high.residual_variance,
                |g| high.inverse(g),
                fs,
                hz,
            )
            .unwrap();
            let amp = |c: &[f64], k: usize| c[2 * k - 1].hypot(c[2 * k]);
            for k in 2..=10 {
                let diff = 20.
                    * ((amp(&db, k) / amp(&db, 1))
                        / (amp(&high.coefficients, k) / amp(&high.coefficients, 1)))
                    .log10();
                assert!(
                    diff.abs() < 0.001,
                    "{fs} order {order} harmonic {k}: {diff}"
                );
            }
            let a = dense.thd_db.unwrap();
            let b = iterative.thd_db.unwrap();
            assert!((a - b).abs() < 0.001);
            // This fixture has exclusively in-band harmonics, no other residual;
            // THD+N uses the same total power denominator, not the THD denominator.
            let thdn = |v: f64| {
                let q = 10_f64.powf(v / 10.);
                10. * (q / (1. + q)).log10()
            };
            assert!((thdn(a) - thdn(b)).abs() < 0.001);
        }
    }
}

#[test]
fn step_128_to_129_has_no_algorithm_jump() {
    for fs in [44100., 48000., 88200., 96000., 176400., 192000.] {
        let mut result = Vec::new();
        for order in [127, 128, 129, 130] {
            let hz = fs / (2. * (order as f64 + 0.5));
            let n = (0.15 * fs) as usize;
            let input = (0..n)
                .map(|i| {
                    let p = std::f64::consts::TAU * hz * i as f64 / fs;
                    0.3 * p.sin() + 0.003 * (p * 2.).sin() + 0.0015 * (p * 3.).cos()
                })
                .collect::<Vec<_>>();
            result.push(fit_details(&input, fs, hz).unwrap().0.thd_db.unwrap());
        }
        assert!(
            result.windows(2).all(|v| (v[0] - v[1]).abs() < 0.001),
            "{fs}: {result:?}"
        );
    }
}

#[test]
fn distortion_settling_uses_half_db_while_gain_stays_strict() {
    let mut row = LocalPower {
        fundamental_db: -6.,
        thd_db: Some(-61.452),
        sigma_fundamental_db: 1e-8,
        sigma_thd_db: Some(0.001),
    };
    let group = [row.clone(), row.clone(), row.clone()];
    assert!(matches!(
        verdict([group.clone(), group.clone(), group.clone()], 0.15),
        TemporalVerdict::SingleAllowed
    ));
    row.fundamental_db = -5.97;
    let moving = [group[0].clone(), group[1].clone(), row];
    assert!(!matches!(
        verdict([moving.clone(), moving.clone(), moving], 0.15),
        TemporalVerdict::SingleAllowed
    ));
}

#[test]
fn harmonic_capture_family_allocates_complete_windows_at_six_rates() {
    for rate in [44100, 48000, 88200, 96000, 176400, 192000] {
        let n = harmonic_capture_frames(rate);
        assert_eq!(
            n,
            if rate > 96000 {
                262144
            } else if rate > 48000 {
                131072
            } else {
                65536
            }
        );
        let hz = (1000. * f64::from(n) / f64::from(rate)).round() * f64::from(rate) / f64::from(n);
        assert!(temporal_window_samples(n as usize, f64::from(rate), hz).is_some());
        for base in [20., 1000.] {
            assert!(temporal_window_samples(rate as usize, f64::from(rate), base).is_some());
        }
    }
}

#[test]
fn full_window_uncertainty_and_movement_are_distinct() {
    use crate::measure_offline::distortion_settlement::{outward, series, Nine};
    let a = [-80.; 7];
    let b = [-79.96; 7];
    let c = [-80.04; 7];
    let quiet = [0.02; 7];
    let noisy = [0.09; 7];
    assert!(matches!(
        series([&a, &b, &c], [&quiet; 3], 0.15),
        Nine::Single { .. }
    ));
    assert!(matches!(
        series([&a, &b, &c], [&noisy; 3], 0.15),
        Nine::NoiseRange { .. }
    ));
    let move_early = [-77., -79., -80., -80., -80., -80., -80.];
    assert_eq!(
        series([&move_early; 3], [&quiet; 3], 0.15),
        Nine::NotSettled
    );
    assert_eq!(outward(-80.123, -79.654), Some([-80.13, -79.65]));
    assert_eq!(outward(-80., -80.), None);
}

#[test]
fn full_window_guards_are_independent_at_six_rates() {
    for rate in [44100, 48000, 88200, 96000, 176400, 192000] {
        let fs = f64::from(rate);
        let lead = temporal_lead_samples(fs);
        let tail = temporal_tail_samples(fs);
        let w = (0.15 * fs).ceil() as usize;
        let n = lead + tail + 3 * w;
        assert_eq!(temporal_window_count(n, fs, w), Some(3));
        assert_eq!(temporal_window_count(n - 1, fs, w), Some(2));
        assert!(temporal_window_samples(n, fs, 1000.).is_some());
        assert!(temporal_window_samples(n - 1, fs, 1000.).is_none());
    }
}
