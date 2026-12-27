//! SMPTE intermodulation is amplitude modulation of the upper carrier. Inputs
//! with a known depth, at every usual rate, read over the product's window.
use super::{analyze_imd_above_pre, Imd, ImdRecipe};
use crate::measure_offline::harmonics::Level;
use std::f64::consts::TAU;

const RATES: [u32; 6] = [44_100, 48_000, 88_200, 96_000, 176_400, 192_000];
const N: usize = 65_536;
const LOW_AMP: f64 = 0.4;
const HIGH_AMP: f64 = 0.1;

/// `returned(l, h)` gets the phases of the 60 Hz and 7 kHz tones.
fn read(rate: u32, returned: impl Fn(f64, f64) -> f64) -> Imd {
    let fs = f64::from(rate);
    let bin = |hz: f64| (hz * N as f64 / fs).round() as usize;
    let (low, high) = (bin(60.0), bin(7000.0));
    let turn = |k: usize, i: usize| TAU * (k * i % N) as f64 / N as f64;
    let (pre, post): (Vec<f64>, Vec<f64>) = (0..N)
        .map(|i| {
            let (l, h) = (turn(low, i), turn(high, i));
            let sent = LOW_AMP * l.sin() + HIGH_AMP * h.sin();
            (f64::from(sent as f32), f64::from(returned(l, h) as f32))
        })
        .unzip();
    analyze_imd_above_pre(&pre, &post, fs, [low, high], ImdRecipe::Smpte).unwrap()
}

/// The difference allowed, in percentage points of modulation depth.
fn depth(got: &Imd, expected: f64, points: f64, what: &str) {
    let Level::ObservedDb(db) = got.total_db else {
        panic!("{what}: {got:?}, expected {expected}");
    };
    let measured = 10f64.powf(db / 20.0);
    println!(
        "TRUTH\tSMPTE\t{what}\t{:.5}\t{:.5}",
        100.0 * expected,
        100.0 * measured
    );
    assert!(
        (measured - expected).abs() <= points / 100.0,
        "{what}: {measured} expected {expected}"
    );
}

#[test]
fn phase_modulation_alone_is_not_intermodulation() {
    for rate in RATES {
        for index in [0.001, 0.01, 0.1, 0.3, 1.5, 2.5, 4.0, 6.0, 8.0] {
            let got = read(rate, |l, h| {
                LOW_AMP * l.sin() + HIGH_AMP * (h + index * l.sin()).sin()
            });
            assert_eq!(got.total_db, Level::BelowFloor, "{rate} {index}: {got:?}");
            assert!(got.limit_db.unwrap() < -100.0, "{rate} {index}: {got:?}");
        }
    }
}

#[test]
fn amplitude_modulation_is_read_at_its_depth() {
    for rate in RATES {
        let one = |l: f64, h: f64, m: f64, index: f64| {
            LOW_AMP * l.sin() + HIGH_AMP * (1.0 + m * l.sin()) * (h + index * l.sin()).sin()
        };
        for m in [0.01, 0.000_1] {
            let got = read(rate, |l, h| one(l, h, m, 0.0));
            depth(&got, m, m, &format!("{rate} AM {m}"));
        }
        let got = read(rate, |l, h| one(l, h, 0.01, 0.1));
        depth(&got, 0.01, 0.01, &format!("{rate} AM 0.01 with PM 0.1"));
        let second = read(rate, |l, h| {
            LOW_AMP * l.sin() + HIGH_AMP * (1.0 + 0.01 * (2.0 * l).sin()) * h.sin()
        });
        depth(&second, 0.01, 0.01, &format!("{rate} AM at twice 60 Hz"));
    }
}

/// Amplitude modulation whose upper sideband was then halved by a high cut.
#[test]
fn unequal_sidebands_are_read_as_the_envelope_they_make() {
    let (m, kept) = (0.01_f64, 0.5_f64);
    // Envelope of the carrier plus the two unequal sidebands, from the formula.
    let (along, across) = (m * (1.0 + kept) / 2.0, m * (1.0 - kept) / 2.0);
    let points = 4096;
    let envelope: Vec<f64> = (0..points)
        .map(|i| {
            let l = TAU * i as f64 / points as f64;
            (1.0 + along * l.sin()).hypot(across * l.cos())
        })
        .collect();
    let mean = envelope.iter().sum::<f64>() / points as f64;
    let part = |order: f64| {
        let (mut re, mut im) = (0.0, 0.0);
        for (i, v) in envelope.iter().enumerate() {
            let a = order * TAU * i as f64 / points as f64;
            re += v * a.cos();
            im += v * a.sin();
        }
        2.0 * f64::hypot(re, im) / points as f64 / mean
    };
    let expected = part(1.0).hypot(part(2.0));
    for rate in RATES {
        let got = read(rate, |l, h| {
            LOW_AMP * l.sin()
                + HIGH_AMP * h.sin()
                + HIGH_AMP * m / 2.0 * ((h - l).cos() - kept * (h + l).cos())
        });
        depth(&got, expected, 0.01, &format!("{rate} AM after a high cut"));
    }
}

#[test]
fn a_second_and_third_order_curve() {
    let (c2, c3): (f64, f64) = (0.01, 0.02);
    let carrier = HIGH_AMP
        + c3 * (1.5 * LOW_AMP * LOW_AMP * HIGH_AMP + 0.75 * HIGH_AMP * HIGH_AMP * HIGH_AMP);
    let first = 2.0 * c2 * LOW_AMP * HIGH_AMP / carrier;
    let second = 1.5 * c3 * LOW_AMP * LOW_AMP * HIGH_AMP / carrier;
    for rate in RATES {
        let got = read(rate, |l, h| {
            let x = LOW_AMP * l.sin() + HIGH_AMP * h.sin();
            x + c2 * x * x + c3 * x * x * x
        });
        depth(&got, first.hypot(second), 0.01, &format!("{rate} curve"));
    }
}

#[test]
fn higher_phase_sidebands_do_not_create_amplitude_modulation() {
    for rate in RATES {
        for pm in [1.5, 2.5, 4.0, 6.0, 8.0] {
            for am in [0.0001_f64, 0.001, 0.01, 0.1] {
                let got = read(rate, |l, h| {
                    LOW_AMP * l.sin() + HIGH_AMP * (1. + am * l.cos()) * (h + pm * l.sin()).sin()
                });
                let Level::ObservedDb(db) = got.total_db else {
                    panic!("missing true AM");
                };
                assert!(
                    (db - 20. * am.log10()).abs() <= 0.1,
                    "{rate} {pm} {am}: {db}"
                );
            }
        }
    }
}

#[test]
fn wide_modulation_never_becomes_a_numeric_result() {
    for rate in RATES {
        for index in [16.0, 20.0, 24.0, 28.0, 32.0] {
            let got = read(rate, |l, h| {
                LOW_AMP * l.sin() + HIGH_AMP * (h + index * l.sin()).sin()
            });
            assert_eq!(got.total_db, Level::OutOfRange, "{rate} {index}: {got:?}");
            assert!(got.limit_db.is_none());
        }
    }
}
