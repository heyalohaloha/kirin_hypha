//! Energy before the peak is reported as what the path added: an ideal path
//! read the same way already has some, and that is not the path's doing.
//! Where the two cannot be told apart there is no number.
use super::floor_tests::{measured, sweep_at, ticket_at};
use super::*;
use std::num::NonZeroU64;

const RATE: u32 = 48_000;

fn pre_peak(pre: &[f32], post: &[f32]) -> Option<f64> {
    let floor = measured(1e-7);
    let tolerance = inverse_floor(pre, RATE, floor).unwrap();
    let id = NonZeroU64::new(1).unwrap();
    let take =
        Take::from_aligned_capture(ticket_at(RATE), id, pre, post, RATE, 0.0, floor).unwrap();
    let parts = Separated::from_measured(&take, RATE, tolerance).unwrap();
    parts.aligned_trace().unwrap().pre_peak_energy_fraction
}

/// The sweep plus delayed (negative: earlier) copies of itself.
fn echoes(pre: &[f32], gain: f32, taps: &[(f32, i64)]) -> Vec<f32> {
    let n = pre.len() as i64;
    (0..n)
        .map(|i| {
            let tap = |&(a, late): &(f32, i64)| a * pre[(i - late).rem_euclid(n) as usize];
            gain * (pre[i as usize] + taps.iter().map(tap).sum::<f32>())
        })
        .collect()
}

#[test]
fn a_flat_path_adds_nothing_before_the_peak() {
    let pre = sweep_at(RATE);
    for gain in [1.0, 0.5, -0.5] {
        let got = pre_peak(&pre, &echoes(&pre, gain, &[])).unwrap();
        assert!(got < 0.005, "{gain} {got}");
    }
}

#[test]
fn an_early_copy_is_counted_by_its_energy() {
    // The main arrival is aligned at zero; a copy one fifth as large comes 96
    // samples earlier, so 0.04 of the 1.04 total lies before the peak.
    let pre = sweep_at(RATE);
    for gain in [1.0, -0.25] {
        let got = pre_peak(&pre, &echoes(&pre, gain, &[(0.2, -96)])).unwrap();
        let truth = 0.04 / 1.04;
        assert!((got - truth).abs() < 0.005, "{truth} {got}");
    }
}

#[test]
fn energy_after_the_peak_is_not_counted_before_it() {
    let pre = sweep_at(RATE);
    let got = pre_peak(&pre, &echoes(&pre, 1.0, &[(0.4, 96)])).unwrap();
    assert!(got < 0.005, "{got}");
    let got = pre_peak(&pre, &echoes(&pre, 1.0, &[(0.2, -96), (0.4, 600)])).unwrap();
    let truth = 0.04 / 1.2;
    assert!((got - truth).abs() < 0.005, "{truth} {got}");
}

#[test]
fn two_comparable_arrivals_get_no_number() {
    // Which of them is "the peak" depends on the band limit, so neither is.
    let pre = sweep_at(RATE);
    assert_eq!(pre_peak(&pre, &echoes(&pre, 1.0, &[(0.9, 96)])), None);
    assert_eq!(pre_peak(&pre, &echoes(&pre, 1.0, &[(0.9, -96)])), None);
}

#[test]
fn a_reshaped_arrival_gets_no_number() {
    // A filtered arrival no longer has the ideal shape, so the part the band
    // limit put before its peak is unknown.
    let pre = sweep_at(RATE);
    let mut low = pre.clone();
    for i in 1..low.len() {
        low[i] = 0.9 * low[i - 1] + 0.1 * pre[i];
    }
    assert_eq!(pre_peak(&pre, &low), None);
    assert_eq!(pre_peak(&pre, &echoes(&pre, 1.0, &[(0.4, 1)])), None);
}

/// Numbers audit 1, counter-example 18: nothing in the path, so nothing comes
/// before the peak (the old reading was 5.70 %).
#[test]
fn numbers1_counter_18_ideal_path_has_no_pre_peak_energy() {
    let pre = sweep_at(RATE);
    let got = pre_peak(&pre, &pre);
    println!(
        "NUM1\t18\t{RATE}\tpre_peak_percent\t{:?}\ttruth 0",
        got.map(|v| 100. * v)
    );
    assert!(got.unwrap() < 0.0005);
}
