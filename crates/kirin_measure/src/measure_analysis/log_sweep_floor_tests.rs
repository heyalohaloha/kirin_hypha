//! Silence references that are tiny but not exact zero (Logic AU) must not let
//! the sweep's own edge leakage show as a harmonic of an empty path.
use super::*;
use crate::measure_auto_inventory::session::{Cell, Family};
use crate::measure_export::{Plan, SignalKind, Source, Wrapper};
use crate::measure_probe_response::{QualifiedSweepObservation, QuietFloor, SweepNoiseFloor};
use crate::measure_probe_signal::program::resolve_cell;
use crate::measure_result_owner::{MeasureResultOwner, MeasureRunContext};
use std::num::NonZeroU64;

pub(super) fn ticket_at(rate: u32) -> crate::measure_probe_response::MeasureTicket {
    MeasureResultOwner::new()
        .unwrap()
        .begin(MeasureRunContext {
            project_hash: "fixture-project".into(),
            pre_instance_id: "fixture-pre".into(),
            post_instance_id: "fixture-post".into(),
            wrapper: Wrapper::Au,
            sample_rate_hz: rate,
            buffer_frames: 512,
            source: Source::Signal,
            plan: Plan {
                id: "safety-17".into(),
                signal: Some(SignalKind::Sweep),
                seed: None,
                levels_dbfs: vec![-60.],
                frequencies_hz: vec![],
                step_frames: vec![],
                sync_prefix: None,
                duration_samples: u64::from(rate) / 5,
                repeats: 1,
                delay_samples: None,
                calibration_id: None,
            },
        })
        .unwrap()
}

fn ticket() -> crate::measure_probe_response::MeasureTicket {
    ticket_at(48_000)
}

pub(super) fn sweep_at(rate: u32) -> Vec<f32> {
    let id = NonZeroU64::new(17).unwrap();
    let cell = Cell::Single(Family::HarmonicSweep);
    let resolved = resolve_cell(cell, rate, id, 100, -1.0).unwrap();
    resolved.program.table().samples().to_vec()
}

fn sweep(rate: u32) -> Vec<f32> {
    sweep_at(rate)
}

/// The floor three identical stationary background readings give.
pub(super) fn measured(rms: f64) -> SweepNoiseFloor {
    let value = rms / f64::from(RESPONSE_FRAMES).sqrt();
    SweepNoiseFloor::from_quiet([[QuietFloor::Measured(value); 2]; 3]).unwrap()
}

fn zero() -> SweepNoiseFloor {
    SweepNoiseFloor::from_quiet([[QuietFloor::VerifiedZero; 2]; 3]).unwrap()
}

struct Read {
    worst: Option<(f64, f64, usize)>,
    all_below: bool,
    second_at_1k: Level,
    third_at_1k: Level,
    bins: usize,
    gain_1k: f64,
}

fn read(pre: &[f32], post: &[f32], floor: SweepNoiseFloor) -> Read {
    let rate = 48_000;
    let ticket = ticket();
    let tolerance = inverse_floor(pre, rate, floor).unwrap();
    let takes = [1, 2, 3].map(|id| {
        let id = NonZeroU64::new(id).unwrap();
        Take::from_aligned_capture(ticket, id, pre, post, rate, 0.0, floor).unwrap()
    });
    let parts = [0, 1, 2].map(|i| Separated::from_measured(&takes[i], rate, tolerance).unwrap());
    let repeated = repeated_orders_with_floor(&parts).unwrap();
    let rows = parts[0].sections().unwrap();
    let mut worst: Option<(f64, f64, usize)> = None;
    for (row, hz) in rows.iter().zip(FREQ) {
        for (k, level) in row.iter().enumerate() {
            if let Some(Level::ObservedDb(db)) = level {
                if worst.is_none_or(|w| *db > w.0) {
                    worst = Some((*db, hz, k + 2));
                }
            }
        }
    }
    let k = FREQ.iter().position(|f| *f == 1000.).unwrap();
    let center = (1000.0 * pre.len() as f64 / f64::from(rate)).round() as usize;
    Read {
        worst,
        all_below: repeated.all_in_band_below_floor,
        second_at_1k: rows[k][0].unwrap(),
        third_at_1k: rows[k][1].unwrap(),
        bins: takes[0]
            .bins()
            .iter()
            .filter(|b| b.gain_db.is_some())
            .count(),
        gain_1k: takes[0].bins()[center].gain_db.unwrap(),
    }
}

/// Logic's AU path reads a tiny non-zero silence, not the exact zero others do.
#[test]
fn an_empty_path_shows_no_harmonic_at_any_silence_level() {
    let pre = sweep(48_000);
    let exact = read(&pre, &pre, zero());
    assert_eq!(exact.worst, None);
    for rms in [1e-12, 1e-10, 1e-9, 1e-8, 5e-8, 1e-7] {
        let got = read(&pre, &pre, measured(rms));
        println!(
            "rms {rms:e}: worst {:?} bins {} gain {}",
            got.worst, got.bins, got.gain_1k
        );
        assert_eq!(got.worst, None, "rms {rms:e}");
        assert!(got.all_below);
        assert_eq!(got.bins, exact.bins);
    }
}

fn distorted(pre: &[f32], db: f64, order: i32) -> Vec<f32> {
    let amplitude = pre.iter().fold(0.0_f64, |a, x| a.max(f64::from(x.abs())));
    let h = 10_f64.powf(db / 20.);
    // c*x^2 has a second harmonic of c*A/2; c*x^3 a third of c*A^2/4.
    let c = if order == 2 {
        2. * h / amplitude
    } else {
        4. * h / amplitude.powi(2)
    };
    pre.iter()
        .map(|x| {
            let x = f64::from(*x);
            (x + c * x.powi(order)) as f32
        })
        .collect()
}

#[test]
fn real_distortion_survives_the_leakage_guard() {
    let pre = sweep(48_000);
    for db in [-60.0_f64, -90.0, -110.0] {
        for order in [2, 3] {
            let got = read(&pre, &distorted(&pre, db, order), measured(1e-10));
            let level = if order == 2 {
                got.second_at_1k
            } else {
                got.third_at_1k
            };
            println!("{db} dBc H{order}: 1k {level:?} worst {:?}", got.worst);
            let Level::ObservedDb(seen) = level else {
                panic!("{db} dBc H{order}: {level:?}");
            };
            assert!((seen - db).abs() < 1.0, "{db} H{order}: {seen}");
        }
    }
    // Exact silence keeps the higher limit it always had.
    let got = read(&pre, &distorted(&pre, -60., 2), zero());
    assert!(matches!(got.second_at_1k, Level::ObservedDb(v) if (v + 60.).abs() < 1.));
}

#[test]
fn leakage_guard_leaves_the_low_end_of_real_distortion() {
    let pre = sweep(48_000);
    for db in [-60.0_f64, -90.0, -110.0] {
        let post = distorted(&pre, db, 2);
        let rate = 48_000;
        let floor = measured(1e-10);
        let tolerance = inverse_floor(&pre, rate, floor).unwrap();
        let id = NonZeroU64::new(1).unwrap();
        let take = Take::from_aligned_capture(ticket(), id, &pre, &post, rate, 0.0, floor).unwrap();
        let rows = Separated::from_measured(&take, rate, tolerance)
            .unwrap()
            .sections()
            .unwrap();
        let kept: Vec<f64> = rows
            .iter()
            .zip(FREQ)
            .filter(|(r, _)| matches!(r[0], Some(Level::ObservedDb(v)) if (v - db).abs() < 3.))
            .map(|(_, hz)| hz)
            .collect();
        println!(
            "{db} dBc H2 kept from {:?} ({} points)",
            kept.first(),
            kept.len()
        );
        assert!(kept.contains(&1000.) && kept.contains(&10000.));
    }
}

/// Linear filters change what leaks; none of them may turn into distortion.
#[test]
fn a_filtered_path_without_distortion_shows_no_harmonic() {
    let pre = sweep(48_000);
    // (pole, gain of the low-passed part): high-pass and low boost or cut.
    for (hz, low) in [(30.0_f64, -1.0), (100., -1.), (100., 3.), (500., -0.75)] {
        let a = (-2. * PI * hz / 48_000.).exp();
        let mut state = 0.;
        let post: Vec<f32> = pre
            .iter()
            .map(|x| {
                state = a * state + (1. - a) * f64::from(*x);
                (f64::from(*x) + low * state) as f32
            })
            .collect();
        let got = read(&pre, &post, measured(1e-10));
        println!("pole {hz} low {low}: worst {:?}", got.worst);
        assert_eq!(got.worst, None, "{hz} {low}");
    }
}

/// A lag estimated just under a whole sample: the capture is cut at the
/// nearest sample and the phase takes the small signed rest.
#[test]
fn a_lag_just_under_a_sample_keeps_its_phase() {
    let source = sweep(48_000);
    let read = QualifiedSweepObservation::from_aligned_capture(
        ticket(),
        NonZeroU64::MIN,
        &source,
        &source,
        48_000,
        9.958,
        zero(),
    )
    .unwrap();
    // The cut capture is the source itself, so only -0.042 sample remains.
    let k = 1365;
    let turn = std::f64::consts::TAU * k as f64 / f64::from(RESPONSE_FRAMES);
    let phase = read.bins()[k].phase_radians.unwrap();
    assert!((phase.abs() - 0.042 * turn).abs() < 1e-3, "{phase}");
}

#[path = "log_sweep_local_floor_tests.rs"]
mod local;
