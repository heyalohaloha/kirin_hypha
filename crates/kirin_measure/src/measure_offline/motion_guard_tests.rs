//! The short-window motion guards: a fixed processor keeps one value, a moving
//! one does not. Every miss is listed with its rate before the test fails.
use super::harmonic_temporal::{
    deterministic_repeat, evidence, evidence_verdict, harmonic_capture_frames, short_moved,
    temporal_window_samples, TemporalEvidence, TemporalVerdict,
};
use super::imd_temporal::{analyze_three, ImdTemporal};
use super::intermodulation::ImdRecipe;
use std::f64::consts::{FRAC_PI_2, TAU};

const RATES: [u32; 6] = [44100, 48000, 88200, 96000, 176400, 192000];
const FIXED: [&str; 5] = ["clean", "noise -90", "noise -70", "clip", "16 bit"];
const MOTIONS: [(f64, f64); 3] = [(10., 6.), (2., 1.), (0.5, 3.)];

/// Gaussian noise of the given RMS from a fixed seed.
fn noise(seed: u64, rms: f64) -> impl FnMut() -> f64 {
    let mut s = seed.wrapping_mul(0x9E37_79B9_7F4A_7C15) | 1;
    let mut uniform = move || {
        s ^= s << 13;
        s ^= s >> 7;
        s ^= s << 17;
        ((s >> 11) as f64 + 0.5) / (1u64 << 53) as f64
    };
    move || rms * (-2. * uniform().ln()).sqrt() * (TAU * uniform()).cos()
}
fn processed(clean: &[f64], case: &str, seed: u64) -> Vec<f64> {
    let peak = clean.iter().fold(0_f64, |m, v| m.max(v.abs()));
    let mut n90 = noise(seed, 10_f64.powf(-90. / 20.));
    let mut n70 = noise(seed, 10_f64.powf(-70. / 20.));
    clean
        .iter()
        .map(|&v| match case {
            "noise -90" => v + n90(),
            "noise -70" => v + n70(),
            "clip" => v.clamp(-0.9 * peak, 0.9 * peak),
            "16 bit" => (v * 32768.).round() / 32768.,
            _ => v,
        })
        .collect()
}
fn gain(t: f64, (hz, db): (f64, f64)) -> f64 {
    10_f64.powf(db * (TAU * hz * t + FRAC_PI_2).sin() / 20.)
}

#[test]
fn smpte_fixed_is_one_value_and_motion_is_not() {
    let mut wrong = Vec::new();
    for rate in RATES {
        let fs = f64::from(rate);
        let signal = |motion: Option<(f64, f64)>| {
            (0..rate as usize)
                .map(|i| {
                    let t = i as f64 / fs;
                    let m = motion.map_or(1., |m| gain(t, m));
                    0.25 * (TAU * 60. * t).sin()
                        + 0.0625 * (1. + 0.03 * m * (TAU * 60. * t).sin()) * (TAU * 7000. * t).sin()
                })
                .collect::<Vec<_>>()
        };
        let verdict = |takes: &[Vec<f64>; 3]| {
            analyze_three(
                takes.each_ref().map(|x| x.as_slice()),
                fs,
                ImdRecipe::Smpte,
                0.5,
            )
        };
        let still = signal(None);
        for case in FIXED {
            let got = verdict(&[1, 2, 3].map(|seed| processed(&still, case, seed)));
            if got != ImdTemporal::SingleAllowed {
                wrong.push(format!("{rate} {case}: {got:?}"));
            }
        }
        for motion in MOTIONS {
            let x = signal(Some(motion));
            let got = verdict(&[x.clone(), x.clone(), x]);
            if got == ImdTemporal::SingleAllowed {
                wrong.push(format!("{rate} {motion:?}: {got:?}"));
            }
        }
    }
    assert!(wrong.is_empty(), "{wrong:#?}");
}

/// One THD capture per case and rate: the evidence and verdict the product forms
/// from three takes. `motion` moves only the second harmonic.
fn harmonic(
    rate: u32,
    motion: Option<(f64, f64)>,
    case: &str,
) -> (Vec<TemporalEvidence>, TemporalVerdict) {
    let fs = f64::from(rate);
    let frames = harmonic_capture_frames(rate) as usize;
    let hz = (1000. * frames as f64 / fs).round() * fs / frames as f64;
    let clean = (0..frames)
        .map(|i| {
            let t = i as f64 / fs;
            let m = motion.map_or(1., |m| gain(t, m));
            0.5 * (TAU * hz * t).sin() + 0.005 * m * (2. * TAU * hz * t).sin()
        })
        .collect::<Vec<_>>();
    let takes = [1, 2, 3].map(|seed| processed(&clean, case, seed));
    let exact = takes[1] == takes[0] && takes[2] == takes[0];
    let found = takes.map(|x| {
        let mut e = evidence(&x, fs, hz).unwrap();
        if exact {
            deterministic_repeat(&mut e);
        }
        e
    });
    let verdict = evidence_verdict(found.clone());
    (found.to_vec(), verdict)
}

#[test]
fn harmonic_guard_is_quiet_when_fixed_and_motion_is_not_one_value() {
    let mut wrong = Vec::new();
    for rate in RATES {
        for case in FIXED {
            let (takes, got) = harmonic(rate, None, case);
            if takes.iter().any(short_moved)
                || matches!(
                    got,
                    TemporalVerdict::Moved | TemporalVerdict::Varying { .. }
                )
            {
                wrong.push(format!("{rate} {case}: {got:?}"));
            }
        }
        for motion in MOTIONS {
            let got = harmonic(rate, Some(motion), "clean").1;
            if got == TemporalVerdict::SingleAllowed {
                wrong.push(format!("{rate} {motion:?}: {got:?}"));
            }
        }
    }
    assert!(wrong.is_empty(), "{wrong:#?}");
}

#[test]
fn harmonic_fixed_is_one_value() {
    let mut wrong = Vec::new();
    for rate in RATES {
        for case in FIXED {
            let got = harmonic(rate, None, case).1;
            if got != TemporalVerdict::SingleAllowed {
                wrong.push(format!("{rate} {case}: {got:?}"));
            }
        }
    }
    assert!(wrong.is_empty(), "{wrong:#?}");
}

/// One slow recovery case that was allowed one number.
struct Recovery {
    name: String,
    /// Shown value minus the true THD inside the window it was read from.
    window_error: f64,
    /// Shown value minus the recovered -40 dB.
    settled_error: f64,
}

/// A recovery of `db` with time constant `tau`, from the head, the middle or
/// before the take. `follows`: a square law after the moving gain, so the
/// fundamental and the THD move together; otherwise only the harmonic moves.
fn recoveries(rate: u32) -> Vec<Recovery> {
    let mut allowed = Vec::new();
    let fs = f64::from(rate);
    let frames = harmonic_capture_frames(rate) as usize;
    let hz = (1000. * frames as f64 / fs).round() * fs / frames as f64;
    let take = frames as f64 / fs;
    let width = temporal_window_samples(frames, fs, hz).unwrap();
    let end = frames - (fs * 0.1).ceil() as usize;
    for tau in [0.3, 1., 3., 10.] {
        for db in [0.1, 0.3, 1., 3.] {
            for (name, start) in [("head", 0.), ("middle", take * 0.5), ("before", -0.5)] {
                for follows in [true, false] {
                    let at = |i: usize| {
                        let t = i as f64 / fs;
                        let moved = if t < start {
                            0.
                        } else {
                            db * (-(t - start) / tau).exp()
                        };
                        let g = 10_f64.powf(moved / 20.);
                        let f = if follows { g } else { 1. };
                        (0.5 * f, 0.005 * f * g)
                    };
                    let x = (0..frames)
                        .map(|i| {
                            let (first, second) = at(i);
                            let p = TAU * hz * i as f64 / fs;
                            first * p.sin() + second * (2. * p).sin()
                        })
                        .collect::<Vec<_>>();
                    // Three identical takes, as the product treats exact repeats.
                    let mut e = evidence(&x, fs, hz).unwrap();
                    deterministic_repeat(&mut e);
                    if evidence_verdict([e.clone(), e.clone(), e.clone()])
                        != TemporalVerdict::SingleAllowed
                    {
                        continue;
                    }
                    let (mut first, mut second) = (0., 0.);
                    for i in end - width..end {
                        let (a, b) = at(i);
                        first += a * a;
                        second += b * b;
                    }
                    let shown = e.coarse[2].thd_db.unwrap();
                    allowed.push(Recovery {
                        name: format!("{rate} tau {tau} {db} dB {name} follows={follows}"),
                        window_error: shown - 10. * (second / first).log10(),
                        settled_error: shown + 40.,
                    });
                }
            }
        }
    }
    allowed
}

fn assert_recoveries(limit: f64, error: impl Fn(&Recovery) -> f64) {
    let allowed = RATES.into_iter().flat_map(recoveries).collect::<Vec<_>>();
    let worst = allowed.iter().map(|r| error(r).abs()).fold(0., f64::max);
    let wrong = allowed
        .iter()
        .filter(|r| error(r).abs() > limit)
        .map(|r| format!("{}: {:+.3} dB", r.name, error(r)))
        .collect::<Vec<_>>();
    println!("SLOW single={} worst={worst:.4} dB", allowed.len());
    assert!(!allowed.is_empty() && wrong.is_empty(), "{wrong:#?}");
}

/// THD on screen is the value while recording.
#[test]
fn slow_recovery_single_value_is_true_inside_its_window() {
    assert_recoveries(0.1, |r| r.window_error);
}

/// The window series line: one number is within 0.5 dB of where it settles.
#[test]
fn slow_recovery_single_value_is_within_the_series_line_of_settled() {
    assert_recoveries(0.5, |r| r.settled_error);
}
