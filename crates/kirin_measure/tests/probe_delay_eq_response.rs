//! The sweep's response behind an equaliser that turns the pilot's peak ahead
//! of the pilot: the delay is read from the mark, the body is cut there, and the
//! sizes are the formula's.
#[path = "c1points/systems.rs"]
#[allow(dead_code)]
mod systems;
use kirin_measure::measure_probe_delay::{estimate_pilot_delay, split_lag};
use kirin_measure::measure_probe_response::{log_sweep::FREQ, QualifiedSweepObservation as Take};
use kirin_measure::measure_probe_signal::{Probe, ProbePlan};
use std::{f64::consts::TAU, num::NonZeroU64};
use systems::*;

/// RBJ high shelf of slope 1.
fn shelf(fs: f64, f0: f64, db: f64) -> Stage {
    let a = 10f64.powf(db / 40.);
    let (s, c) = (TAU * f0 / fs).sin_cos();
    let r = a.sqrt() * s * std::f64::consts::SQRT_2;
    let a0 = (a + 1.) - (a - 1.) * c + r;
    Stage::Biquad([
        a * ((a + 1.) + (a - 1.) * c + r) / a0,
        -2. * a * ((a - 1.) + (a + 1.) * c) / a0,
        a * ((a + 1.) + (a - 1.) * c - r) / a0,
        2. * ((a - 1.) - (a + 1.) * c) / a0,
        ((a + 1.) - (a - 1.) * c - r) / a0,
    ])
}

/// RBJ peak of Q 1.
fn bell(fs: f64, f0: f64, db: f64) -> Stage {
    let a = 10f64.powf(db / 40.);
    let (s, c) = (TAU * f0 / fs).sin_cos();
    let al = s / 2.;
    let a0 = 1. + al / a;
    Stage::Biquad([
        (1. + al * a) / a0,
        -2. * c / a0,
        (1. - al * a) / a0,
        -2. * c / a0,
        (1. - al / a) / a0,
    ])
}

#[test]
fn the_response_behind_a_high_boost_is_the_formula() {
    let mut wrong = Vec::new();
    for rate in RATES {
        let fs = f64::from(rate);
        // The table of a signal take: the sync prefix, then the sweep.
        let table = ProbePlan {
            rate_hz: rate,
            seed: 17,
            sync_peak_dbfs: Some(-60.),
            probe: Probe::Sweep { peak_dbfs: -18. },
        }
        .build_offline()
        .unwrap();
        let (mark, pre) = table.samples().split_at(table.sync_frames());
        let paths = [
            ("shelf +3.5", shelf(fs, 5_000., 3.5)),
            ("shelf +4", shelf(fs, 5_000., 4.)),
            ("shelf +6", shelf(fs, 5_000., 6.)),
            ("shelf +12", shelf(fs, 5_000., 12.)),
            ("peak +6", bell(fs, 5_000., 6.)),
        ];
        for (name, stage) in paths {
            let stages = [stage];
            let mut sent = mark.to_vec();
            sent.extend_from_slice(pre);
            sent.resize(sent.len() + 4_096, 0.);
            let back = response(&stages, &sent);
            let found = estimate_pilot_delay(mark, &back[..mark.len() + 1_000], rate, 1_000);
            let lag = match found {
                Ok(found) => found.lag_samples,
                Err(error) => {
                    wrong.push(format!("{rate} {name}: {error:?}"));
                    continue;
                }
            };
            let start = mark.len() + split_lag(lag).0 as usize;
            let take = Take::from_aligned_capture(
                ticket(rate),
                NonZeroU64::new(1).unwrap(),
                pre,
                &back[start..start + pre.len()],
                rate,
                lag,
                zero(),
            )
            .unwrap();
            let (mut read, mut worst) = (0, 0_f64);
            for f in FREQ.iter().filter(|f| **f <= 0.432 * fs) {
                let k = (f * 131_072. / fs).round() as usize;
                let bin = &take.bins()[k];
                let truth = truth(&stages, fs, k as f64 * fs / 131_072.);
                if let Some(gain) = bin.gain_db {
                    read += 1;
                    worst = worst.max((gain - 20. * truth.norm().log10()).abs());
                }
            }
            if read < 25 || worst > 0.05 {
                wrong.push(format!("{rate} {name}: read {read}, worst {worst} dB"));
            }
        }
    }
    assert!(wrong.is_empty(), "{}:\n{}", wrong.len(), wrong.join("\n"));
}
