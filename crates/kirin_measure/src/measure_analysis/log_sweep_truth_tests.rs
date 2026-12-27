//! What the order separation reads for paths whose harmonics are known.
use super::floor_tests::{measured, sweep_at, ticket_at};
use super::*;
use crate::measure_probe_response::{QuietFloor, SweepNoiseFloor};
use std::num::NonZeroU64;

const RATES: [u32; 6] = [44_100, 48_000, 88_200, 96_000, 176_400, 192_000];

fn zero() -> SweepNoiseFloor {
    SweepNoiseFloor::from_quiet([[QuietFloor::VerifiedZero; 2]; 3]).unwrap()
}

/// `pre` plus one harmonic of exactly `db` relative to it (Chebyshev).
fn harmonic(pre: &[f32], order: usize, db: f64) -> Vec<f32> {
    let a = pre.iter().fold(0.0_f64, |m, x| m.max(f64::from(x.abs())));
    let h = 10_f64.powf(db / 20.);
    pre.iter()
        .map(|x| {
            let x = f64::from(*x);
            let u = x / a;
            let (mut t0, mut t1) = (1., u);
            for _ in 1..order {
                (t0, t1) = (t1, 2. * u * t1 - t0);
            }
            (x + h * a * t1) as f32
        })
        .collect()
}

fn separated(rate: u32, pre: &[f32], post: &[f32], floor: SweepNoiseFloor, id: u64) -> Separated {
    let quiet = silence(rate);
    let outside = Outside {
        after: &[],
        quiet: &quiet,
    };
    separated_for(ticket_at(rate), rate, pre, post, outside, floor, id).expect("separated")
}

/// Half a second of quiet output.
fn silence(rate: u32) -> Vec<f32> {
    vec![0.; rate as usize / 2]
}

/// Takes of one repeat set share their ticket.
fn separated_for(
    ticket: crate::measure_probe_response::MeasureTicket,
    rate: u32,
    pre: &[f32],
    post: &[f32],
    outside: Outside<'_>,
    floor: SweepNoiseFloor,
    id: u64,
) -> Option<Separated> {
    let id = NonZeroU64::new(id).unwrap();
    let take = Take::from_aligned_capture(ticket, id, pre, post, rate, 0.0, floor).unwrap();
    let tolerance = inverse_floor(pre, rate, floor).unwrap();
    // None: a response bin is below the capture noise, so nothing is read.
    let part = Separated::from_measured(&take, rate, tolerance)?;
    Some(part.with_reference(pre, floor, outside).expect("reference"))
}

struct Random(u64);

impl Random {
    fn unit(&mut self) -> f64 {
        self.0 ^= self.0 << 13;
        self.0 ^= self.0 >> 7;
        self.0 ^= self.0 << 17;
        (self.0 >> 11) as f64 / (1u64 << 53) as f64
    }
    fn gauss(&mut self) -> f64 {
        (-2. * (1. - self.unit()).ln()).sqrt() * (2. * PI * self.unit()).cos()
    }
}

/// Paths that add no harmonic. Noise and hum differ from take to take.
fn harmless(kind: usize, pre: &[f32], rate: u32, random: &mut Random) -> Vec<f32> {
    let db = |v: f64| 10_f64.powf(v / 20.);
    let lsb24 = 2_f64.powi(-23);
    match kind {
        0 => pre.to_vec(),
        1 => {
            let gain = db(-12. * random.unit()) as f32;
            pre.iter().map(|x| x * gain).collect()
        }
        2 | 3 => {
            let step = if kind == 2 { lsb24 * 256. } else { lsb24 };
            pre.iter()
                .map(|x| {
                    let tpdf = random.unit() - random.unit();
                    (((f64::from(*x) / step + tpdf).round()) * step) as f32
                })
                .collect()
        }
        4 | 5 => {
            let rms = db(if kind == 4 { -70. } else { -100. });
            pre.iter()
                .map(|x| (f64::from(*x) + rms * random.gauss()) as f32)
                .collect()
        }
        // A short dry/wet mix, and dither that repeats the same sequence.
        7 => (0..pre.len())
            .map(|i| 0.8 * pre[i] + 0.2 * pre[i.saturating_sub(1)])
            .collect(),
        8 => harmless(2, pre, rate, random),
        9 => harmless(3, pre, rate, random),
        // Triangular noise of one 16-bit step, added without rounding.
        10 => pre
            .iter()
            .map(|x| (f64::from(*x) + lsb24 * 256. * (random.unit() - random.unit())) as f32)
            .collect(),
        _ => {
            let phase = 2. * PI * random.unit();
            pre.iter()
                .enumerate()
                .map(|(i, x)| {
                    let t = 2. * PI * 50. * i as f64 / f64::from(rate);
                    (f64::from(*x) + db(-80.) * (t + phase).sin()) as f32
                })
                .collect()
        }
    }
}

/// These start their random numbers afresh at every take.
const SAME_SEED: [usize; 4] = [1, 8, 9, 10];

const HARMLESS: [&str; 11] = [
    "identity",
    "gain",
    "dither16",
    "dither24",
    "noise-70",
    "noise-100",
    "hum-80",
    "drywet",
    "dither16-same",
    "dither24-same",
    "tpdf-same",
];

/// Short by default; KIRIN_FULL_TRUTH=1 runs 200 seeds at every rate.
#[test]
fn paths_without_harmonics_never_report_one() {
    let full = std::env::var_os("KIRIN_FULL_TRUTH").is_some();
    let rates: &[u32] = if full { &RATES } else { &[48_000] };
    let seeds = if full { 200 } else { 2 };
    let mut wrong = Vec::new();
    for &rate in rates {
        let pre = sweep_at(rate);
        let mut found = [0usize; HARMLESS.len()];
        let mut unread = [0usize; HARMLESS.len()];
        for seed in 0..seeds {
            for (kind, found) in found.iter_mut().enumerate() {
                let mut random = Random(0x9e37_79b9_7f4a_7c15 ^ (seed * 31 + kind as u64 + 1));
                // The same processor for all three takes; only its noise moves.
                let gain_seed = random.0;
                let ticket = ticket_at(rate);
                let parts = [1, 2, 3].map(|id| {
                    if SAME_SEED.contains(&kind) {
                        random = Random(gain_seed);
                    }
                    let post = harmless(kind, &pre, rate, &mut random);
                    if SAME_SEED.contains(&kind) {
                        random = Random(gain_seed);
                    }
                    let quiet = harmless(kind, &silence(rate), rate, &mut random);
                    let outside = Outside {
                        after: &[],
                        quiet: &quiet,
                    };
                    separated_for(ticket, rate, &pre, &post, outside, zero(), id)
                });
                let [Some(a), Some(b), Some(c)] = parts else {
                    unread[kind] += 1;
                    continue;
                };
                let parts = [a, b, c];
                // Only takes that repeat their noise ask for the higher margin.
                let same = Separated::margin_for(&parts) == SAME_NOISE_MARGIN;
                assert_eq!(same, (8..=10).contains(&kind), "{rate} {kind} {seed}");
                let rows = repeated_orders_with_floor(&parts).unwrap().rows;
                for (row, hz) in rows.iter().zip(FREQ) {
                    for (k, value) in row.iter().enumerate() {
                        if let Repeatability::Measured { db, .. } = value {
                            *found += 1;
                            let order = k + 2;
                            println!(
                                "POINT25\t{rate}\t{}\t{seed}\tH{order}\t{hz}\t{db:.2}",
                                HARMLESS[kind]
                            );
                        }
                    }
                }
            }
        }
        println!("FALSE25\t{rate}\t{seeds}\t{HARMLESS:?}\t{found:?}\tunread {unread:?}");
        if found != [0; HARMLESS.len()] {
            wrong.push((rate, found));
        }
    }
    assert!(wrong.is_empty(), "{wrong:?}");
}

/// Every order, a short list of levels: what is read is within 1 dB.
#[test]
fn known_harmonics_are_read_within_one_db() {
    let full = std::env::var_os("KIRIN_FULL_TRUTH").is_some();
    let rates: &[u32] = if full { &RATES } else { &[48_000] };
    for &rate in rates {
        let pre = sweep_at(rate);
        for order in 2..=5 {
            for db in [-60.0_f64, -100.] {
                let post = harmonic(&pre, order, db);
                let part = separated(rate, &pre, &post, zero(), 1);
                let mut read = 0;
                for (row, hz) in part.sections().unwrap().iter().zip(FREQ) {
                    if let Some(Level::ObservedDb(v)) = row[order - 2] {
                        assert!((v - db).abs() <= 1.01, "{rate} H{order} {db} at {hz}: {v}");
                        read += 1;
                    }
                }
                assert!(read >= 13, "{rate} H{order} {db}: {read} points");
            }
        }
    }
}

/// Audit counter-example: a line that keeps its phase in all three takes passes
/// every repeat check, and a broadband floor reads it 32 dB too low.
#[test]
fn a_line_with_one_phase_is_not_a_harmonic() {
    let full = std::env::var_os("KIRIN_FULL_TRUTH").is_some();
    let rates: &[u32] = if full { &RATES } else { &[48_000] };
    for &rate in rates {
        let pre = sweep_at(rate);
        for (hz, peak) in [(1500., 5e-7), (50., 1e-4), (6000., 2e-6)] {
            let line = |input: &[f32]| -> Vec<f32> {
                input
                    .iter()
                    .enumerate()
                    .map(|(i, x)| {
                        let t = 2. * PI * hz * i as f64 / f64::from(rate);
                        (f64::from(*x) + peak * t.sin()) as f32
                    })
                    .collect()
            };
            let n = f64::from(crate::measure_probe_signal::RESPONSE_FRAMES);
            let measured = QuietFloor::Measured(peak / 2_f64.sqrt() / n.sqrt());
            let floor =
                SweepNoiseFloor::from_quiet([[QuietFloor::VerifiedZero, measured]; 3]).unwrap();
            // With the quiet output, and with none to read lines from.
            for quiet in [line(&silence(rate)), Vec::new()] {
                let ticket = ticket_at(rate);
                let parts = [1, 2, 3].map(|id| {
                    let outside = Outside {
                        after: &[],
                        quiet: &quiet,
                    };
                    separated_for(ticket, rate, &pre, &line(&pre), outside, floor, id)
                });
                let [Some(a), Some(b), Some(c)] = parts else {
                    println!("UNREAD25\t{rate}\t{hz}");
                    continue;
                };
                let rows = repeated_orders_with_floor(&[a, b, c]).unwrap().rows;
                let found: Vec<_> = rows
                    .iter()
                    .zip(FREQ)
                    .filter(|(row, _)| {
                        row.iter()
                            .any(|v| matches!(v, Repeatability::Measured { .. }))
                    })
                    .collect();
                assert!(found.is_empty(), "{rate} {hz} Hz: {found:?}");
            }
            // A real harmonic well above the line is still read.
            let post = line(&harmonic(&pre, 3, -60.));
            let quiet = line(&silence(rate));
            let ticket = ticket_at(rate);
            let Some(part) = separated_for(
                ticket,
                rate,
                &pre,
                &post,
                Outside {
                    after: &[],
                    quiet: &quiet,
                },
                floor,
                1,
            ) else {
                assert!(rate > 48_000, "{rate} {hz} Hz unread");
                continue;
            };
            let read = part
                .sections()
                .unwrap()
                .iter()
                .filter(
                    |row| matches!(row[1], Some(Level::ObservedDb(v)) if (v + 60.).abs() <= 1.01),
                )
                .count();
            assert!(read >= 13, "{rate} {hz} Hz: {read} points");
        }
    }
}

#[derive(Clone, Copy, Debug)]
enum Linear {
    Gain(f64),
    /// RBJ biquad: kind (0 low pass, 1 high pass, 2 notch), hz, Q.
    Biquad(u8, f64, f64),
    /// x + 0.8 x delayed by this many milliseconds.
    Comb(f64),
}

const LINEAR: [Linear; 9] = [
    Linear::Gain(1.),
    Linear::Gain(0.5),
    Linear::Biquad(0, 200., std::f64::consts::FRAC_1_SQRT_2),
    Linear::Biquad(1, 100., std::f64::consts::FRAC_1_SQRT_2),
    Linear::Biquad(2, 1000., 80.),
    Linear::Comb(1.),
    Linear::Comb(5.),
    Linear::Comb(40.),
    Linear::Comb(400.),
];

fn filter(kind: Linear, input: &[f64], rate: u32) -> Vec<f64> {
    match kind {
        Linear::Gain(g) => input.iter().map(|x| g * x).collect(),
        Linear::Comb(ms) => {
            let d = (ms * f64::from(rate) / 1000.).round() as usize;
            (0..input.len())
                .map(|i| input[i] + if i >= d { 0.8 * input[i - d] } else { 0. })
                .collect()
        }
        Linear::Biquad(shape, hz, q) => {
            let w = 2. * PI * hz / f64::from(rate);
            let (c, alpha) = (w.cos(), w.sin() / (2. * q));
            let b = match shape {
                0 => [(1. - c) / 2., 1. - c, (1. - c) / 2.],
                1 => [(1. + c) / 2., -(1. + c), (1. + c) / 2.],
                _ => [1., -2. * c, 1.],
            };
            let a = [1. + alpha, -2. * c, 1. - alpha];
            let (mut x, mut y) = ([0.; 2], [0.; 2]);
            input
                .iter()
                .map(|&v| {
                    let out =
                        (b[0] * v + b[1] * x[0] + b[2] * x[1] - a[1] * y[0] - a[2] * y[1]) / a[0];
                    (x, y) = ([v, x[0]], [out, y[0]]);
                    out
                })
                .collect()
        }
    }
}

/// H640: a linear path has no harmonic at any point, however uneven its
/// response. The true value of every row is zero.
#[test]
fn linear_paths_never_report_a_harmonic() {
    let full = std::env::var_os("KIRIN_FULL_TRUTH").is_some();
    let rates: &[u32] = if full { &RATES } else { &[48_000] };
    let mut failures = Vec::new();
    for &rate in rates {
        let pre = sweep_at(rate);
        for kind in LINEAR {
            // The sweep, then silence: the quiet output starts 0.75 s later.
            let mut input: Vec<f64> = pre.iter().map(|x| f64::from(*x)).collect();
            input.resize(pre.len() + rate as usize * 5 / 4, 0.);
            let out: Vec<f32> = filter(kind, &input, rate)
                .iter()
                .map(|v| *v as f32)
                .collect();
            let quiet = &out[out.len() - rate as usize / 2..];
            let ticket = ticket_at(rate);
            let parts = [1, 2, 3].map(|id| {
                let outside = Outside {
                    after: &out[pre.len()..pre.len() + rate as usize],
                    quiet,
                };
                separated_for(ticket, rate, &pre, &out[..pre.len()], outside, zero(), id)
            });
            let [Some(a), Some(b), Some(c)] = parts else {
                println!("UNREADLTI\t{rate}\t{kind:?}");
                continue;
            };
            let parts = [a, b, c];
            let mut worst: Option<(f64, f64, usize)> = None;
            let mut count = 0;
            for part in &parts {
                for (row, hz) in part.sections().unwrap().iter().zip(FREQ) {
                    for (j, value) in row.iter().enumerate() {
                        if let Some(Level::ObservedDb(db)) = value {
                            count += 1;
                            if worst.is_none_or(|w| *db > w.0) {
                                worst = Some((*db, hz, j + 2));
                            }
                        }
                    }
                }
            }
            println!(
                "LTI\t{rate}\t{kind:?}\tobserved {}\tworst {worst:?}",
                count / 3
            );
            if count > 0 {
                failures.push(format!("{rate} {kind:?} {} {worst:?}", count / 3));
            }
        }
    }
    assert!(failures.is_empty(), "{failures:#?}");
}

/// Sensitivity near the whole floor (margins included, not the raw leakage).
/// A value is kept only within 0.1 dB, and 6 dB above the floor cannot promise
/// that everywhere. The smallest margin that gave a value, measured in 1 dB
/// steps at 48 kHz (H2 / H3): 100 Hz 6 / 8 dB, 1 kHz 0 / 1 dB, 5 kHz 1 / 0 dB.
/// So 1 dB above the largest of them every point is read; under it a point may
/// show no number, never a wrong one.
#[test]
fn a_harmonic_above_the_floor_is_read_at_its_size() {
    const READ_AT: i32 = 9;
    let rate = 48_000;
    let ticket = ticket_at(rate);
    let pre = sweep_at(rate);
    let quiet = silence(rate);
    let floor = measured(1e-7);
    let read = |post: &[f32]| {
        let outside = Outside {
            after: &[],
            quiet: &quiet,
        };
        separated_for(ticket, rate, &pre, post, outside, floor, 1).expect("separated")
    };
    let clean = read(&pre);
    for order in [2_usize, 3] {
        for hz in [100.0_f64, 1000., 5000.] {
            for margin in [3, 6, READ_AT] {
                let db = clean.floor_dbc(order, hz).unwrap() + f64::from(margin);
                let post = harmonic(&pre, order, db);
                let i = FREQ.iter().position(|f| *f == hz).unwrap();
                let got = read(&post).sections().unwrap()[i][order - 2];
                println!("floor+{margin} H{order} {hz} Hz: {db:.1} dBc read {got:?}");
                match got {
                    Some(Level::ObservedDb(v)) => {
                        assert!((v - db).abs() <= 0.1, "H{order} {hz} +{margin}: {db} {v}")
                    }
                    _ => assert!(margin < READ_AT, "H{order} {hz} +{margin}: {db} {got:?}"),
                }
            }
        }
    }
}

/// Numbers audit 1, counter-example 2.3: a 1.5 kHz line of peak 5e-7 with one
/// phase in all takes. The path adds no harmonic (truth: none at any order).
#[test]
fn numbers1_counter_2_3_hum_of_one_phase_is_no_harmonic() {
    let rate = 48_000;
    let pre = sweep_at(rate);
    let add = |input: &[f32]| -> Vec<f32> {
        let at = |i: usize| 5e-7 * (2. * PI * 1500. * i as f64 / f64::from(rate)).sin();
        let each = input.iter().enumerate();
        each.map(|(i, x)| (f64::from(*x) + at(i)) as f32).collect()
    };
    let n = f64::from(crate::measure_probe_signal::RESPONSE_FRAMES);
    let heard = QuietFloor::Measured(5e-7 / 2_f64.sqrt() / n.sqrt());
    let floor = SweepNoiseFloor::from_quiet([[QuietFloor::VerifiedZero, heard]; 3]).unwrap();
    let (post, quiet) = (add(&pre), add(&silence(rate)));
    let ticket = ticket_at(rate);
    let parts = [1, 2, 3].map(|id| {
        let outside = Outside {
            after: &[],
            quiet: &quiet,
        };
        separated_for(ticket, rate, &pre, &post, outside, floor, id).expect("separated")
    });
    let rows = repeated_orders_with_floor(&parts).unwrap().rows;
    let values: Vec<_> = rows
        .iter()
        .zip(FREQ)
        .flat_map(|(row, hz)| row.iter().enumerate().map(move |(j, v)| (hz, j + 2, v)))
        .filter(|(_, _, v)| matches!(v, Repeatability::Measured { .. }))
        .collect();
    println!(
        "NUM1\t2.3\t{rate}\tharmonic_values\t{}\ttruth 0 values\t{values:?}",
        values.len()
    );
    assert!(values.is_empty());
}
