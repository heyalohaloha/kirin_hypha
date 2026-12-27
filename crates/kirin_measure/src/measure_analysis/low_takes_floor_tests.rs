//! FULL 182: each order has its own floor, and a tone that did not return
//! is not counted as clean.
use super::*;

/// The low harmonic take with `add` laid over the returned samples.
fn harmonic_take(edit: impl Fn(&mut [f32], &[low::Part])) -> Metric {
    let pre = body(Family::LowHarmonics);
    let mut post = pre.clone();
    edit(&mut post, &low::harmonic_parts(RATE));
    let take = (&pre[..], &post[..]);
    rows(Family::LowHarmonics, &[take; 3], RATE).remove(0)
}

fn add_sine(window: &mut [f32], hz: f64, amplitude: f64) {
    for (n, v) in window.iter_mut().enumerate() {
        *v += (amplitude * (TAU * hz * n as f64 / FS).sin()) as f32;
    }
}

#[test]
fn hum_under_one_order_does_not_hide_another_order() {
    // 202 Hz hum in the quiet window, a real third order of the 101 Hz tone.
    let m = harmonic_take(|post, parts| {
        add_sine(&mut post[parts[0].window.clone()], 202., 1.0e-5);
        add_sine(&mut post[parts[3].window.clone()], 303., 1.0e-5);
    });
    let expected = 20. * (1.0e-5 / 10_f64.powf(low::HARMONIC_PEAK_DBFS / 20.)).log10();
    assert_eq!(m.state, Measured, "{}", m.basis);
    let found = m.value.unwrap();
    assert!((found - expected).abs() < 0.1, "{expected} {found}");
}

#[test]
fn a_tone_that_did_not_come_back_is_not_counted_as_clean() {
    let drop_41 = |post: &mut [f32], parts: &[low::Part]| post[parts[1].all.clone()].fill(0.);
    let m = harmonic_take(drop_41);
    assert_eq!((m.state, m.value), (NotMeasured, None));
    assert_eq!(m.basis, "some_low_tones_did_not_return");
    // What the returned tones did show is still a value, and says so.
    let m = harmonic_take(|post, parts| {
        drop_41(post, parts);
        add_sine(&mut post[parts[3].window.clone()], 303., 1.0e-3);
    });
    assert_eq!(m.state, Measured);
    assert!(
        m.basis.ends_with("some tones did not return"),
        "{}",
        m.basis
    );
}

/// Numbers audit 1, counter-example 12: 101 Hz, hum of 1e-5 at 202 Hz while
/// quiet, a real third order of 1e-5 at 303 Hz.
#[test]
fn numbers1_counter_12_third_order_over_hum_at_the_second() {
    let truth = 20. * (1.0e-5 / 10_f64.powf(low::HARMONIC_PEAK_DBFS / 20.)).log10();
    let m = harmonic_take(|post, parts| {
        add_sine(&mut post[parts[0].window.clone()], 202., 1.0e-5);
        add_sine(&mut post[parts[3].window.clone()], 303., 1.0e-5);
    });
    println!(
        "NUM1\t12\t{RATE}\tworst_order_dBc\t{:?} {:?}\ttruth {truth:.4}\t{}",
        m.state, m.value, m.basis
    );
    assert!((m.value.unwrap() - truth).abs() < 0.1);
}
