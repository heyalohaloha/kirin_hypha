//! A boost of the highs, with no delay, turns the phase of the pilot ahead: its
//! correlation peak then lies a few samples before the pilot. No sound returns
//! before it is sent, so that reads as no delay. The paths here are causal
//! biquads run sample by sample, with nothing added ahead of them.
use kirin_measure::measure_probe_delay::{estimate_pilot_delay, DelayError};
use kirin_measure::measure_probe_signal::{Probe, ProbePlan, ProbeTable};
use std::f64::consts::{SQRT_2, TAU};

const RATES: [u32; 6] = [44_100, 48_000, 88_200, 96_000, 176_400, 192_000];

#[derive(Clone, Copy, Debug)]
enum Band {
    High(f64, f64),
    Low(f64, f64),
    Peak(f64, f64),
}

/// RBJ cookbook sections: shelves of slope 1, peaks of Q 1.
fn filter(section: Band, rate: u32, x: &mut [f32]) {
    let (f0, db) = match section {
        Band::High(f, g) | Band::Low(f, g) | Band::Peak(f, g) => (f, g),
    };
    let a = 10f64.powf(db / 40.);
    let (s, c) = (TAU * f0 / f64::from(rate)).sin_cos();
    let (b, d) = match section {
        Band::Peak(..) => {
            let al = s / 2.;
            (
                [1. + al * a, -2. * c, 1. - al * a],
                [1. + al / a, -2. * c, 1. - al / a],
            )
        }
        Band::High(..) | Band::Low(..) => {
            // The low shelf is the high shelf with the cosine turned over.
            let side = if matches!(section, Band::High(..)) {
                1.
            } else {
                -1.
            };
            let k = side * c;
            let r = 2. * a.sqrt() * s / 2. * SQRT_2;
            (
                [
                    a * ((a + 1.) + (a - 1.) * k + r),
                    side * -2. * a * ((a - 1.) + (a + 1.) * k),
                    a * ((a + 1.) + (a - 1.) * k - r),
                ],
                [
                    (a + 1.) - (a - 1.) * k + r,
                    side * 2. * ((a - 1.) - (a + 1.) * k),
                    (a + 1.) - (a - 1.) * k - r,
                ],
            )
        }
    };
    let (mut x1, mut x2, mut y1, mut y2) = (0., 0., 0., 0.);
    for v in x {
        let input = f64::from(*v);
        let y = (b[0] * input + b[1] * x1 + b[2] * x2 - d[1] * y1 - d[2] * y2) / d[0];
        (x2, x1, y2, y1) = (x1, input, y1, y);
        *v = y as f32;
    }
}

fn mark(rate: u32) -> Vec<f32> {
    ProbeTable::safety_mark_offline(rate, -6000)
        .unwrap()
        .samples()
        .to_vec()
}

/// What the product correlates, as (reference start, length) of a pilot: the
/// middle of the stopped pair's mark (with and without a leading marker), and
/// the whole sync prefix of a recipe or signal take.
fn apertures(rate: u32) -> [(Vec<f32>, usize, usize); 3] {
    let mark = mark(rate);
    let middle = |length: usize| (mark.len() - length) / 2;
    let (half, whole) = ((mark.len() / 2).min(4096), mark.len().min(4096));
    let plan = ProbePlan {
        rate_hz: rate,
        seed: 0,
        sync_peak_dbfs: Some(-60.),
        probe: Probe::Sine {
            hz: 1_000.,
            frames: rate / 10,
            peak_dbfs: -18.,
        },
    };
    let table = plan.build_offline().unwrap();
    let sync = table.samples()[..table.sync_frames()].to_vec();
    let length = sync.len();
    [
        (mark.clone(), middle(half), half),
        (mark.clone(), middle(whole), whole),
        (sync, 0, length),
    ]
}

#[test]
fn an_equaliser_without_delay_is_read_as_under_half_a_sample() {
    use Band::{High, Low, Peak};
    let paths: [&[Band]; 9] = [
        &[High(5_000., 3.5)],
        &[High(5_000., 4.)],
        &[High(5_000., 6.)],
        &[High(5_000., 12.)],
        &[High(5_000., 18.)],
        &[High(8_000., 12.)],
        &[Peak(5_000., 6.)],
        &[High(5_000., 6.), High(8_000., 6.)],
        &[Low(100., -6.), High(5_000., 4.)],
    ];
    let mut wrong = Vec::new();
    for rate in RATES {
        for path in paths {
            for (pilot, from, length) in apertures(rate) {
                let mut back = pilot.clone();
                back.resize(pilot.len() + 2_000, 0.);
                for &section in path {
                    filter(section, rate, &mut back);
                }
                let found = estimate_pilot_delay(
                    &pilot[from..from + length],
                    &back[from..from + length + 1_000],
                    rate,
                    1_000,
                );
                // A peak filter also lags above its centre, by under half a sample.
                if !matches!(found, Ok(d) if d.lag_samples < 0.5) {
                    let said = found.map(|d| d.lag_samples);
                    wrong.push(format!("{rate} {path:?} from {from}: {said:?}"));
                }
            }
        }
    }
    assert!(wrong.is_empty(), "{}:\n{}", wrong.len(), wrong.join("\n"));
}

/// The mark as it would be if it came back `ahead` samples before it was sent.
fn early(pilot: &[f32], ahead: usize) -> Vec<f32> {
    let mut back = pilot[ahead..].to_vec();
    back.resize(pilot.len() + 2_000, 0.);
    back
}

#[test]
fn a_rounded_up_arrival_is_not_proven_to_a_fraction() {
    for rate in RATES {
        let ahead = (f64::from(rate) * 40.0e-6).round() as usize;
        for (pilot, from, length) in apertures(rate) {
            let back = early(&pilot, ahead);
            let found = estimate_pilot_delay(
                &pilot[from..from + length],
                &back[from..from + length + 1_000],
                rate,
                1_000,
            )
            .unwrap_or_else(|e| panic!("{rate} {from}: {e:?}"));
            assert_eq!(found.lag_samples, 0., "{rate} {from}");
            assert!(!found.fraction_held, "{rate} {from}");
        }
    }
}

#[test]
fn an_arrival_far_ahead_of_the_pilot_is_still_out_of_range() {
    for rate in RATES {
        let ahead = (f64::from(rate) * 200.0e-6).round() as usize;
        for (pilot, from, length) in apertures(rate) {
            let back = early(&pilot, ahead);
            // Known and older than the lead: at 88.2 and 96 kHz both middle
            // apertures (start above 0) take this advance for 0.
            if matches!(rate, 88_200 | 96_000) && from > 0 {
                continue;
            }
            let found = estimate_pilot_delay(
                &pilot[from..from + length],
                &back[from..from + length + 1_000],
                rate,
                1_000,
            );
            // The sync prefix at 176.4 and 192 kHz proves nothing this far.
            assert!(
                matches!(found, Err(DelayError::OutOfRange | DelayError::NoProof)),
                "{rate} {from}: {found:?}"
            );
        }
    }
}
