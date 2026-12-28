//! Hum that is in the output on its own must not be counted as crosstalk.
use super::*;
use crate::measure_probe_response::{log_sweep::FREQ, QuietFloor, SweepNoiseFloor};
use std::f64::consts::TAU;

const RATE: u32 = 48_000;
const HUM: f64 = 5.0e-7;

/// Left-only sweep in, `leak` of it on the right, the same 50 Hz hum on both.
fn cross_at(leak: f32, hz: f64) -> (Option<StereoTransferCell>, Option<StereoTransferCell>) {
    let plan = StereoSweepPlan::prepare(StereoStimulusBasis::LeftRight, RATE, -18., -18.).unwrap();
    let pre = plan.render_pass_offline(StereoStimulusAxis::Left).unwrap();
    let hum = |n: usize| (HUM * (TAU * 50. * n as f64 / f64::from(RATE)).sin()) as f32;
    let post: Vec<f32> = pre
        .iter()
        .enumerate()
        .flat_map(|(n, &[l, r])| [l + hum(n), r + leak * l + hum(n)])
        .collect();
    let quiet = QuietFloor::Measured(9.77e-10);
    let floor = SweepNoiseFloor::from_quiet([[quiet; 2]; 3]).unwrap();
    // What the path holds once the sweep is over: the hum, the same every take.
    let quiet: Vec<f32> = (0..RATE as usize / 2).flat_map(|n| [hum(n); 2]).collect();
    let take = (&post[..], &quiet[..]);
    let rows = plan
        .one_axis(
            StereoStimulusAxis::Left,
            &pre,
            [take; 3],
            [0.; 3],
            floor,
            &FREQ,
        )
        .unwrap();
    let grid = FREQ.iter().position(|&f| f == hz).unwrap();
    let taps = rows[grid].1;
    (taps[0][0], taps[1][0])
}

#[test]
fn synchronous_hum_is_not_read_as_crosstalk() {
    let (direct, cross) = cross_at(0., 50.);
    assert!(direct.unwrap().gain_db.abs() < 0.05);
    assert_eq!(cross, None, "hum read as leakage");
}

#[test]
fn a_real_leak_stays_readable_beside_the_hum() {
    for hz in [50., 1000.] {
        let found = cross_at(0.01, hz).1.expect("leak lost").gain_db;
        assert!((found + 40.).abs() < 0.1, "{hz}: {found}");
    }
}

/// Numbers audit 1, counter-example 16: sweep on the left only, the same 50 Hz
/// hum (peak 5e-7) on both. There is no transfer to the right.
#[test]
fn numbers1_counter_16_synchronous_hum_is_no_crosstalk() {
    for hz in [50., 63., 1000.] {
        if !FREQ.contains(&hz) {
            continue;
        }
        let (direct, cross) = cross_at(0., hz);
        println!(
            "NUM1\t16\t{RATE}\t{hz} Hz\tdirect {:?}\tcross {:?}\ttruth none",
            direct.map(|c| c.gain_db),
            cross.map(|c| c.gain_db)
        );
        assert_eq!(cross, None);
    }
}
