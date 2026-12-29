use super::*;
use crate::measure_probe_signal::{Probe, ProbePlan};
use std::f64::consts::TAU;

fn pilot() -> Vec<f32> {
    let table = ProbePlan {
        rate_hz: 48_000,
        seed: 0,
        sync_peak_dbfs: Some(-60.0),
        probe: Probe::Sine {
            hz: 1000.0,
            frames: 960,
            peak_dbfs: -18.0,
        },
    }
    .build_offline()
    .unwrap();
    table.samples()[..table.sync_frames()].to_vec()
}

#[test]
fn actual_pilot_finds_zero_one_and_64_samples() {
    let p = pilot();
    for lag in [0, 1, 64] {
        let mut capture = vec![0.0; p.len() + 100];
        capture[lag..lag + p.len()].copy_from_slice(&p);
        let observed = estimate_pilot_delay(&p, &capture, 48_000, 100).unwrap();
        assert!((observed.lag_samples - lag as f64).abs() < 0.01);
    }
}

#[test]
fn band_limited_fractional_fixture_finds_1000_point_5_samples() {
    let shape = |i: f64| {
        let x = (i - 511.5) / 160.0;
        (TAU * (0.061 * x + 1.4 * x * x + 5.0 * x)).cos() * (-x * x).exp()
    };
    let p: Vec<f32> = (0..1024).map(|i| shape(f64::from(i)) as f32).collect();
    let c: Vec<f32> = (0..(1024 + 1100))
        .map(|i| shape(f64::from(i) - 1000.5) as f32)
        .collect();
    let observed = estimate_pilot_delay(&p, &c, 48_000, 1100).unwrap();
    assert!((observed.lag_samples - 1000.5).abs() < 0.01);
}

#[test]
fn silence_and_distinct_equal_peaks_are_not_a_single_delay() {
    let p = pilot();
    assert_eq!(
        estimate_pilot_delay(&p, &vec![0.0; p.len() + 100], 48_000, 100),
        Err(DelayError::NoProof)
    );
    let mut echoes = vec![0.0; p.len() * 3];
    echoes[128..128 + p.len()].copy_from_slice(&p);
    let start = p.len() + 200;
    echoes[start..start + p.len()].copy_from_slice(&p);
    assert_eq!(
        estimate_pilot_delay(&p, &echoes, 48_000, start + 100),
        Err(DelayError::Ambiguous)
    );
}

#[test]
fn three_passes_do_not_hide_real_drift_or_unproved_runs() {
    let run = |lag_samples| PilotDelay {
        lag_samples,
        normalized_peak: 0.99,
        two_arrivals: None,
        frequency_range: None,
        frequency_bands: 3,
        fraction_held: true,
    };
    assert_eq!(
        consistent_delay([run(64.1), run(64.3), run(64.2)], 1.0),
        Ok(64.2)
    );
    assert_eq!(
        consistent_delay([run(64.0), run(64.1), run(65.0)], 1.0),
        Err(DelayError::Unstable)
    );
    assert_eq!(
        consistent_delay([run(f64::NAN), run(64.1), run(65.0)], 1.0),
        Err(DelayError::NoProof)
    );
}

#[test]
fn a_moving_path_gives_its_middle_arrival_and_a_changed_one_gives_none() {
    let run = |lag_samples| PilotDelay {
        lag_samples,
        normalized_peak: 0.99,
        two_arrivals: None,
        frequency_range: None,
        frequency_bands: 3,
        fraction_held: true,
    };
    let limit = same_path_samples(48_000);
    assert_eq!(limit, 96.0);
    let middle = |a, b, c| consistent_delay([run(a), run(b), run(c)], limit);
    assert_eq!(middle(64.0, 74.0, 60.0), Ok(64.0));
    assert_eq!(middle(64.0, 74.0, 160.0), Err(DelayError::Unstable));
}

/// Second-order all-pass sections turn a pilot by 360 degrees each.
#[test]
fn a_pilot_turned_by_crossovers_is_found_and_unrelated_sound_is_not() {
    let pilot = pilot();
    let mut capture = vec![0.0_f32; 300];
    capture.extend(&pilot);
    capture.resize(pilot.len() + 9_000, 0.0);
    for hz in [120.0_f64, 500.0, 2_000.0, 6_000.0] {
        let w = std::f64::consts::TAU * hz / 48_000.0;
        let alpha = w.sin() * std::f64::consts::FRAC_1_SQRT_2;
        let c = [
            -2.0 * w.cos() / (1.0 + alpha),
            (1.0 - alpha) / (1.0 + alpha),
        ];
        let mut s = [0.0_f64; 2];
        for x in &mut capture {
            let input = f64::from(*x);
            let y = c[1] * input + s[0];
            s = [c[0] * input - c[0] * y + s[1], input - c[1] * y];
            *x = y as f32;
        }
    }
    let found = estimate_pilot_delay(&pilot, &capture, 48_000, 8_000).unwrap();
    assert!(found.normalized_peak < MIN_CORRELATION, "{found:?}");
    assert!((300.0..400.0).contains(&found.lag_samples), "{found:?}");
    let mut seed = 1_u32;
    let mut low = 0.0_f32;
    for lowpass in [1.0_f32, 0.05, 0.005] {
        for x in &mut capture {
            seed = seed.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
            low += lowpass * (seed as i32 as f32 * 1.0e-10 - low);
            *x = low;
        }
        let noise = estimate_pilot_delay(&pilot, &capture, 48_000, 8_000);
        assert_eq!(noise, Err(DelayError::NoProof), "{lowpass}");
    }
}

/// A filter that has nearly rung out leaves rounding only: never a match.
#[test]
fn the_last_decay_of_a_filter_is_not_a_second_pilot() {
    let pilot = pilot();
    let mut capture = pilot.clone();
    let mut tail = 1.0e-3_f32;
    capture.extend((0..60_000).map(|_| {
        tail *= 0.9985;
        tail
    }));
    let found = estimate_pilot_delay(&pilot, &capture, 48_000, 50_000).unwrap();
    assert!(found.lag_samples.abs() < 1.0, "{found:?}");
}

#[test]
fn reused_capture_or_changed_prepare_epoch_does_not_prove_repeatability() {
    let route = Route {
        plan: 1,
        prepare_epoch: 2,
        exact_pair: 3,
    };
    let take = |capture_epoch, lag_samples| PilotTake {
        route,
        rate_hz: 48_000,
        capture_epoch,
        delay: PilotDelay {
            lag_samples,
            normalized_peak: 0.9,
            two_arrivals: None,
            frequency_range: None,
            frequency_bands: 3,
            fraction_held: true,
        },
        by_size: None,
    };
    let [a, b, c] = [take(9, 64.0), take(11, 64.1), take(10, 64.2)];
    assert_eq!(consistent_pilot_takes([a, b, c]), Ok(64.1));
    assert_eq!(consistent_pilot_takes([a, a, c]), Err(DelayError::NoProof));
    assert_eq!(
        consistent_pilot_takes([
            a,
            b,
            PilotTake {
                rate_hz: 44_100,
                ..c
            }
        ]),
        Err(DelayError::NoProof)
    );
    assert_eq!(
        consistent_pilot_takes([
            a,
            b,
            PilotTake {
                route: Route {
                    prepare_epoch: 3,
                    ..route
                },
                ..c
            }
        ]),
        Err(DelayError::NoProof)
    );
}

#[test]
fn a_lag_is_cut_at_the_nearest_sample() {
    for (lag, whole) in [(9.958, 10.0), (10.042, 10.0), (10.5, 11.0), (0.0, 0.0)] {
        let (cut, rest) = split_lag(lag);
        assert_eq!(cut, whole, "{lag}");
        assert!((cut + rest - lag).abs() < 1e-12 && rest.abs() <= 0.5);
    }
}

#[path = "arrival_tests.rs"]
mod arrivals;

#[test]
fn real_chirp_frac_boundary_matches_within_two_hundredths() {
    for rate in [44100, 48000, 88200, 96000, 176400, 192000] {
        let n = 4096usize;
        let k = (0.45 * f64::from(rate) / 100.).ln() * f64::from(rate) / (n - 1) as f64;
        let fade = (f64::from(rate) * 0.005).min((n - 1) as f64 * 0.5);
        let wave = |t: f64| {
            let edge = t.min((n - 1) as f64 - t);
            let w = 0.5 - 0.5 * (std::f64::consts::PI * (edge / fade).clamp(0., 1.)).cos();
            (w * (TAU * 100. * (k * t.clamp(0., (n - 1) as f64) / f64::from(rate)).exp_m1() / k)
                .sin()) as f32
        };
        let p: Vec<_> = (0..n).map(|i| wave(i as f64)).collect();
        for base in [0., 1., 63., 999., 2047., 4095., 3000., 1234., 5., 123.] {
            for step in 0..20 {
                let wanted = base + 0.05 * f64::from(step);
                let c: Vec<_> = (0..n + 4097).map(|i| wave(i as f64 - wanted)).collect();
                let got = estimate_pilot_delay(&p, &c, rate, 4097).unwrap();
                assert!(
                    (got.lag_samples - wanted).abs() <= 0.02,
                    "{rate} {wanted}: {got:?}"
                );
            }
        }
    }
}

#[test]
fn negative_peak_outside_the_phase_lead_is_not_admitted() {
    // 2 samples ahead is now an EQ's phase lead; 10 (208 us) is beyond it.
    let p = pilot();
    let c: Vec<_> = (0..p.len() + 100)
        .map(|i| p.get(i + 10).copied().unwrap_or(0.))
        .collect();
    assert_eq!(
        estimate_pilot_delay(&p, &c, 48000, 100),
        Err(DelayError::OutOfRange)
    );
}

/// N1876 actual non-RT product estimator; the host declaration is not an
/// input to this estimator. Its full admission/return route is a separate test.
#[test]
fn n1876_physical_delay_and_declared_metadata_grid() {
    let p = pilot();
    let max = 96_000;
    let route = Route {
        plan: 1,
        prepare_epoch: 2,
        exact_pair: 3,
    };
    for d in [0_usize, 1, 480, 4800, 48_000, 144_000] {
        let mut capture = vec![0.; p.len() + max];
        if d + p.len() <= capture.len() {
            capture[d..d + p.len()].copy_from_slice(&p);
        }
        // 4 declarations are metadata only, and must not change the measured result.
        for declaration in [0, d, d / 2, 2 * d] {
            let observed = [1, 2, 3]
                .map(|epoch| PilotTake::from_capture(route, epoch, 48_000, &p, &capture, max));
            if d > max {
                assert!(observed.iter().all(Result::is_err), "{d} / {declaration}");
            } else {
                let readings = observed.map(Result::unwrap);
                let value = consistent_pilot_takes(readings).unwrap();
                assert!(
                    (value - d as f64).abs() < 0.01,
                    "{d}/{declaration}: {value}"
                );
            }
        }
    }
}
#[test]
fn n1876_same_path_change_does_not_produce_single_delay() {
    let p = pilot();
    let route = Route {
        plan: 1,
        prepare_epoch: 2,
        exact_pair: 3,
    };
    for delays in [[0, 0, 0], [0, 1, 0], [480, 481, 480], [480, 960, 480]] {
        let takes = delays
            .into_iter()
            .enumerate()
            .map(|(i, d)| {
                let mut c = vec![0.; p.len() + 2000];
                c[d..d + p.len()].copy_from_slice(&p);
                PilotTake::from_capture(route, i as u64 + 1, 48_000, &p, &c, 2000).unwrap()
            })
            .collect::<Vec<_>>();
        let spread = *delays.iter().max().unwrap() - *delays.iter().min().unwrap();
        let got = consistent_pilot_takes([takes[0], takes[1], takes[2]]);
        assert_eq!(got.is_ok(), spread == 0, "{delays:?}: {got:?}");
    }
}
#[test]
fn n1876_fractional_delays_independent_analytic_waveform() {
    let shape = |x: f64| {
        let q = (x - 511.5) / 160.;
        (TAU * (0.061 * q + 1.4 * q * q + 5. * q)).cos() * (-q * q).exp()
    };
    let p = (0..1024)
        .map(|i| shape(i as f64) as f32)
        .collect::<Vec<_>>();
    for d in [0.25, 0.5, 0.75, 1.25, 480.25, 4800.25] {
        let c = (0..1024 + 5_000)
            .map(|i| shape(i as f64 - d) as f32)
            .collect::<Vec<_>>();
        let got = estimate_pilot_delay(&p, &c, 48_000, 5_000)
            .unwrap()
            .lag_samples;
        assert!((got - d).abs() < 0.01, "{d}: {got}");
    }
}
