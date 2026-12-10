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
    };
    assert_eq!(
        consistent_delay([run(64.1), run(64.3), run(64.2)]),
        Ok(64.2)
    );
    assert_eq!(
        consistent_delay([run(64.0), run(64.1), run(65.0)]),
        Err(DelayError::Unstable)
    );
    assert_eq!(
        consistent_delay([run(f64::NAN), run(64.1), run(65.0)]),
        Err(DelayError::NoProof)
    );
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
        },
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
