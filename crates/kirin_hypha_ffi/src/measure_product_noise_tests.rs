//! The quiet reference against backgrounds whose size is known from how they
//! were made: noise of one size per sample, and tones with whole cycles in
//! every 100 ms window.
use super::*;
use kirin_measure::{
    measure_probe_gate::{HostFormat, Wrapper},
    measure_probe_response::SweepNoiseFloor,
    measure_probe_signal::RESPONSE_FRAMES,
};
use std::f64::consts::{PI, SQRT_2};

const RATES: [u32; 6] = [44_100, 48_000, 88_200, 96_000, 176_400, 192_000];
const ROUTE: Route = Route {
    plan: 1,
    prepare_epoch: 1,
    exact_pair: 1,
};

type Made = Box<dyn Fn(usize) -> f64>;

fn clock(position: i64) -> ProbeRenderClock {
    ProbeRenderClock {
        source: kirin_measure::CaptureClockSource::AudioRenderTimeline,
        clock_id: 1,
        epoch: 1,
        position,
    }
}

fn db(value: f64) -> f64 {
    10_f64.powf(value / 20.)
}

/// White noise of exactly one size in every sample.
fn white(i: usize, size: f64) -> f64 {
    let mut x = (i as u64)
        .wrapping_add(1)
        .wrapping_mul(0x9E37_79B9_7F4A_7C15);
    x = (x ^ (x >> 30)).wrapping_mul(0xBF58_476D_1CE4_E5B9);
    x = (x ^ (x >> 27)).wrapping_mul(0x94D0_49BB_1331_11EB);
    if (x ^ (x >> 31)) >> 63 == 0 {
        size
    } else {
        -size
    }
}

fn tone(i: usize, rate: u32, hz: f64, peak: f64) -> f64 {
    peak * (2. * PI * hz * i as f64 / f64::from(rate)).sin()
}

/// One second of both sides in blocks, then the pair's references.
fn heard(
    rate: u32,
    pre: impl Fn(usize) -> [f64; 2],
    post: impl Fn(usize) -> [f64; 2],
) -> Option<[QuietFloor; 2]> {
    let (mut a, mut b) = (QuietInput::prepared(rate), QuietInput::prepared(rate));
    let frames = rate as usize;
    for start in (0..frames).step_by(512) {
        let n = 512.min(frames - start);
        let side = |ch: usize| -> Vec<f64> { (start..start + n).map(|i| pre(i)[ch]).collect() };
        let (left, right) = (side(0), side(1));
        let peak = left.iter().chain(&right).fold(0_f64, |p, v| p.max(v.abs()));
        let facts = BlockEvidence {
            host: HostFormat {
                host_id: 0,
                host_version: 0,
                wrapper: Wrapper::Vst3,
            },
            sample_rate: rate,
            frames: n as u32,
            transport: Transport::Stopped,
            recording: Some(false),
            offline: Some(false),
            bypass: Some(false),
            position: Some(start as i64),
            callback_ns: Some(1),
            input_peak: Some(peak as f32),
            route: Some(ROUTE),
            post_muted: None,
        };
        a.observe_pre(
            Some(&left),
            Some(&right),
            facts,
            Some(clock(start as i64)),
            ROUTE,
        );
        let input: Vec<f32> = (start..start + n)
            .flat_map(|i| post(i).map(|v| v as f32))
            .collect();
        b.observe_post(&input, 2, n as u32, rate, Some(clock(start as i64)));
    }
    a.pair(&b, clock(frames as i64), frames as i64, rate)
}

const ZERO: [f64; 2] = [0.; 2];

/// The reference of a background of this RMS.
fn assert_reads(found: QuietFloor, rms: f64, what: &str) {
    let truth = rms / f64::from(RESPONSE_FRAMES).sqrt();
    let QuietFloor::Measured(value) = found else {
        panic!("{what}: {found:?} for a background of {rms}");
    };
    let error = 20. * (value / truth).log10();
    assert!(error.abs() <= 0.1, "{what}: {error} dB from the truth");
}

#[test]
fn what_the_processing_adds_of_its_own_is_measured() {
    for rate in RATES {
        let cases: [(&str, Made, f64); 3] = [
            ("white -85", Box::new(|i| white(i, db(-85.))), db(-85.)),
            (
                "hum 60 -70",
                Box::new(move |i| tone(i, rate, 60., db(-70.))),
                db(-70.) / SQRT_2,
            ),
            (
                "hum 50 and harmonics",
                Box::new(move |i| {
                    tone(i, rate, 50., db(-70.))
                        + tone(i, rate, 150., db(-80.))
                        + tone(i, rate, 250., db(-86.))
                }),
                (db(-70.).powi(2) + db(-80.).powi(2) + db(-86.).powi(2)).sqrt() / SQRT_2,
            ),
        ];
        for (what, made, rms) in cases {
            let what = format!("{rate} {what}");
            let [pre, post] = heard(rate, |_| ZERO, |i| [made(i); 2]).expect(&what);
            assert_eq!(pre, QuietFloor::VerifiedZero, "{what}");
            assert_reads(post, rms, &what);
        }
        let what = format!("{rate} left only");
        let [_, post] = heard(rate, |_| ZERO, |i| [white(i, db(-85.)), 0.]).expect(&what);
        assert_reads(post, db(-85.), &what);
        let what = format!("{rate} right only");
        let [_, post] = heard(rate, |_| ZERO, |i| [0., white(i, db(-85.))]).expect(&what);
        assert_reads(post, db(-85.), &what);
    }
}

#[test]
fn a_tail_that_is_still_falling_gives_no_value() {
    for rate in RATES {
        let tail = |i: usize| [white(i, db(-70. - 10. * i as f64 / f64::from(rate))); 2];
        assert_eq!(heard(rate, |_| ZERO, tail), None, "{rate}");
        // A ringing tone away from the mains lines, falling as fast.
        let ring = |i: usize| [tone(i, rate, 977., db(-70. - 10. * i as f64 / f64::from(rate))); 2];
        assert_eq!(heard(rate, |_| ZERO, ring), None, "{rate} ring");
    }
}

#[test]
fn sound_left_at_the_input_or_a_number_that_is_not_one_gives_no_value() {
    for rate in RATES {
        let noise = |i| [white(i, db(-85.)); 2];
        assert_eq!(heard(rate, noise, noise), None, "{rate}");
        let broken = |i| [if i == 100 { f64::NAN } else { 0. }; 2];
        let last = rate as usize - 100;
        let late = |i| [if i == last { f64::INFINITY } else { 0. }; 2];
        assert_eq!(heard(rate, |_| ZERO, late), None, "{rate}");
        // Before the four windows, a broken sample only restarts them.
        assert_eq!(
            heard(rate, |_| ZERO, broken),
            Some([QuietFloor::VerifiedZero; 2]),
            "{rate}"
        );
    }
}

#[test]
fn silence_and_one_unchanging_value_give_no_number() {
    for rate in RATES {
        // Three takes each, as one reference is made.
        for held in [[0.; 2], [1e-4; 2], [-3e-3, 0.25], [0.1, 0.]] {
            let takes = [(); 3].map(|()| heard(rate, |_| ZERO, |_| held).expect("a pair"));
            assert_eq!(takes, [[QuietFloor::VerifiedZero; 2]; 3], "{rate} {held:?}");
            assert!(SweepNoiseFloor::from_quiet(takes).unwrap().has_limit());
        }
    }
}

/// The POST reference of exactly four windows of this mono signal, PRE silent.
fn four(rate: u32, post: &[f64]) -> Option<QuietFloor> {
    let frames = post.len();
    assert_eq!(frames, rate as usize / 10 * 4);
    let (mut a, mut b) = (QuietInput::prepared(rate), QuietInput::prepared(rate));
    a.push(
        frames as u32,
        rate,
        Some(clock(0)),
        false,
        std::iter::repeat_n(ZERO, frames),
    );
    let input: Vec<f32> = post.iter().map(|&v| v as f32).collect();
    b.observe_post(&input, 1, frames as u32, rate, Some(clock(0)));
    let end = frames as i64;
    a.pair(&b, clock(end), end, rate).map(|[_, post]| post)
}

/// A background that the N1827 judgement (R4) called steady: a 50 Hz line and a
/// 977 Hz tone that rise together by 3, 6 or 12 dB across the four windows.
#[test]
fn a_rising_tone_behind_a_mains_line_gives_no_value() {
    for rate in RATES {
        let n = rate as usize / 10;
        let made = |gain: f64| -> Vec<f64> {
            (0..4 * n)
                .map(|i| {
                    let t = i as f64 / f64::from(rate);
                    let a = db(gain * (i / n) as f64 / 3.) * 1e-7;
                    a * ((2. * PI * 50. * t).sin() + 0.3 * (2. * PI * 977. * t + 0.2).sin())
                })
                .collect()
        };
        assert!(four(rate, &made(0.)).is_some(), "{rate}");
        for gain in [3., 6., 12.] {
            assert_eq!(four(rate, &made(gain)), None, "{rate} {gain}");
        }
    }
}

/// The 600 steady backgrounds of N1827 R4: up to 20 harmonics of a hum a little
/// off the mains, every other one with noise. No more than 6 may be refused.
#[test]
fn a_steady_hum_off_the_mains_keeps_its_value() {
    fn random(state: &mut u64) -> f64 {
        *state ^= *state << 13;
        *state ^= *state >> 7;
        *state ^= *state << 17;
        (*state >> 11) as f64 / (1_u64 << 53) as f64
    }
    let frequencies = [49.8, 49.9, 50.1, 50.2, 59.8, 59.9, 60.1, 60.2];
    let mut refused = 0;
    for rate in RATES {
        for i in 0..100 {
            let mut state = 2342 + u64::from(rate) * 100 + i as u64;
            let phase: Vec<f64> = (0..i % 20 + 1)
                .map(|_| 2. * PI * random(&mut state) - PI)
                .collect();
            let mut x: Vec<f64> = (0..rate as usize / 10 * 4)
                .map(|j| {
                    let t = j as f64 / f64::from(rate);
                    let part = |(k, p): (usize, &f64)| {
                        let k = (k + 1) as f64;
                        (2. * PI * frequencies[i % 8] * k * t + p).sin() / k
                    };
                    phase.iter().enumerate().map(part).sum()
                })
                .collect();
            let rms = (x.iter().map(|v| v * v).sum::<f64>() / x.len() as f64).sqrt();
            for v in &mut x {
                let noise = if i % 2 == 1 {
                    let (a, b) = (random(&mut state), random(&mut state));
                    0.3 * (-2. * (-a).ln_1p()).sqrt() * (2. * PI * b).cos()
                } else {
                    0.
                };
                *v = (*v / rms + noise) * 1e-7;
            }
            refused += usize::from(four(rate, &x).is_none());
        }
    }
    println!("steady hum off the mains: 600 cases, {refused} refused");
    assert!(refused <= 6, "{refused}");
}
