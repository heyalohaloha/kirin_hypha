use super::*;
use std::f64::consts::TAU;

const LINE: f64 = 0.02;
const LOCAL_LINE: f64 = 0.05;
const WINDOW: f64 = 0.15;
/// Where the first window starts in a one-second point.
const FIRST: f64 = 0.45;
/// Short readings per window (25 ms each).
const PARTS: usize = 6;

/// Short readings of `level(t)` across the three windows, and their means.
fn read(level: impl Fn(f64) -> f64) -> ([f64; 3], Vec<f64>) {
    let part = WINDOW / PARTS as f64;
    let local: Vec<f64> = (0..3 * PARTS)
        .map(|i| {
            let start = FIRST + i as f64 * part;
            (0..50)
                .map(|k| level(start + part * (f64::from(k) + 0.5) / 50.0))
                .sum::<f64>()
                / 50.0
        })
        .collect();
    let windows = std::array::from_fn(|w| {
        local[w * PARTS..(w + 1) * PARTS].iter().sum::<f64>() / PARTS as f64
    });
    (windows, local)
}

fn judge(windows: [f64; 3], local: &[f64], sigma: f64) -> Settling {
    let readings = Readings {
        windows,
        sigmas: [sigma / (PARTS as f64).sqrt(); 3],
        hop: WINDOW,
        local,
        local_sigma: sigma,
    };
    settle(readings, LINE, LOCAL_LINE).unwrap()
}

/// A return made of exponential stages (size in dB, time constant in seconds).
fn stages(parts: &[(f64, f64)]) -> ([f64; 3], Vec<f64>) {
    read(|t| parts.iter().map(|&(a, tau)| a * (-t / tau).exp()).sum())
}

fn settling(windows: [f64; 3], local: &[f64]) -> (f64, f64) {
    match judge(windows, local, 0.0) {
        Settling::Settling { low, high } => (low, high),
        other => panic!("{windows:?} {other:?}"),
    }
}

#[test]
fn a_straight_path_is_its_last_window() {
    let got = judge([-6.0, -6.0005, -6.0003], &[-6.0; 18], 0.0);
    assert_eq!(got, Settling::Single(-6.0003));
}

/// With no noise at all, differences in the last digits are rounding, not a
/// level that moves further with each window.
#[test]
fn rounding_alone_has_no_direction() {
    for step in [1e-12, -1e-12, 1e-10, -1e-10] {
        let windows = [-6.0, -6.0 + step, -6.0 + 3.0 * step];
        let got = judge(windows, &[-6.0; 18], 0.0);
        assert_eq!(got, Settling::Single(windows[2]), "{step}");
    }
}

/// Bit-identical takes have no noise, yet the samples and the ripple of a settled
/// compressor still move the windows by this much. Both once showed in REAPER as
/// a level that never settles.
#[test]
fn a_settled_level_read_from_played_samples_has_no_direction() {
    for step in [1e-8, -1e-7, 1.9e-7, -1e-6, 9e-6, -5.2e-5, 9e-5] {
        for shape in [[0.0, 1.0, 3.0], [0.0, 1.0, 2.0], [0.0, 1.0, 1.999_999]] {
            let windows = shape.map(|k| -6.0 + k * step);
            let got = judge(windows, &windows, 0.0);
            assert_eq!(got, Settling::Single(windows[2]), "{step} {shape:?}");
        }
    }
}

/// The same shape above what the samples can resolve is a level that keeps moving.
#[test]
fn growing_steps_above_the_samples_are_still_settling_without_noise() {
    for step in [1.1e-4, -1.1e-4, 1e-3] {
        let windows = [-6.0, -6.0 + step, -6.0 + 3.0 * step];
        let (low, high) = settling(windows, &windows);
        assert!(low <= windows[2] && high >= windows[2], "{step}");
    }
}

/// Windows within the line of each other, yet the level has 0.14 dB to go.
#[test]
fn a_fast_and_a_slow_return_are_still_settling() {
    let windows = [0.142_908, 0.140_258, 0.138_127];
    assert!(windows[0] - windows[2] < LINE);
    let (low, high) = settling(windows, &windows);
    assert!(low <= 0.0 && high >= windows[2], "{low} {high}");
}

/// A one-second release, from either side: the spread alone would pass.
#[test]
fn a_one_second_return_is_still_settling_in_either_direction() {
    for size in [0.11, -0.11] {
        let (windows, local) = stages(&[(size, 1.0)]);
        assert!((windows[0] - windows[2]).abs() < LINE, "{windows:?}");
        assert!(windows[2].abs() > LINE, "{windows:?}");
        let (low, high) = settling(windows, &local);
        assert!((low..=high).contains(&0.0), "{low} {high}");
    }
}

#[test]
fn two_stages_are_still_settling() {
    for parts in [[(3.0, 0.05), (0.15, 4.0)], [(2.85, 0.06), (0.15, 10.0)]] {
        let (windows, local) = stages(&parts);
        assert!(windows[2].abs() > LINE, "{windows:?}");
        settling(windows, &local);
    }
}

/// The windows average a slow wobble away; the short readings do not.
#[test]
fn a_wobble_never_becomes_one_number() {
    for hz in [1.0, 4.0, 10.0] {
        for i in 0..100 {
            let phase = TAU * f64::from(i) / 100.0;
            let (windows, local) = read(|t| 0.2 * (TAU * hz * t + phase).sin());
            let got = judge(windows, &local, 0.0);
            assert!(!matches!(got, Settling::Single(_)), "{hz} {i} {got:?}");
        }
    }
}

#[test]
fn noise_alone_is_rarely_called_a_change() {
    let mut state = 0x1783_u64;
    let mut unit = move || {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        ((state >> 11) as f64 + 0.5) / (1u64 << 53) as f64
    };
    for sigma in [0.000_05, 0.002, 0.02] {
        let mut counts = [0usize; 4];
        for _ in 0..1000 {
            let local: Vec<f64> = (0..3 * PARTS)
                .map(|_| 1.0 + sigma * (-2.0 * unit().ln()).sqrt() * (TAU * unit()).cos())
                .collect();
            let windows = std::array::from_fn(|w| {
                local[w * PARTS..(w + 1) * PARTS].iter().sum::<f64>() / PARTS as f64
            });
            counts[match judge(windows, &local, sigma) {
                Settling::Single(_) => 0,
                Settling::Settling { .. } => 1,
                Settling::Moving { .. } => 2,
                Settling::Noise { .. } => 3,
            }] += 1;
        }
        println!("NOISE sigma={sigma} single/settling/moving/noise={counts:?}");
        assert!(counts[2] <= 10, "{sigma} {counts:?}");
        // Noise some 63 dB or more under the tone still gives a number.
        if sigma < 0.000_1 {
            assert!(counts[0] >= 990, "{counts:?}");
        }
    }
}

/// Whatever two stages in one direction, of up to 10 s, are mixed, a single
/// value is within the line of where the level ends.
#[test]
fn a_single_value_is_within_the_line_for_returns_up_to_ten_seconds() {
    let times: Vec<f64> = (0..=30)
        .map(|i| 0.01 * 1000f64.powf(f64::from(i) / 30.0))
        .collect();
    let sizes = [0.01, 0.05, 0.2, 1.0, 6.0];
    let (mut single, mut worst) = (0, 0.0_f64);
    for &t1 in &times {
        for &t2 in &times {
            for a in sizes {
                for b in sizes {
                    for way in [1.0, -1.0] {
                        let (windows, local) = stages(&[(way * a, t1), (way * b, t2)]);
                        if let Settling::Single(v) = judge(windows, &local, 0.0) {
                            single += 1;
                            worst = worst.max(v.abs());
                        }
                    }
                }
            }
        }
    }
    println!("TWO STAGES single={single} worst={worst}");
    assert!(single > 0 && worst <= LINE, "{single} {worst}");
}

/// Not told apart, and not counted as passing the line: two returns in
/// opposite directions that turn inside the windows read as one value. This
/// records that the pair exists.
#[test]
fn opposite_returns_turning_inside_the_windows_cannot_be_told_apart() {
    let (windows, local) = stages(&[(0.2, 1.0), (-1.0, 10.0)]);
    let got = judge(windows, &local, 0.0);
    assert!(
        matches!(got, Settling::Single(v) if v.abs() > 0.8),
        "{got:?}"
    );
}
