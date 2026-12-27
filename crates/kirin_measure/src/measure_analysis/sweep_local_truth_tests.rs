//! Twenty-four processings whose harmonics are computed outside the reading
//! (a long steady sine through the same formula), at every rate, three levels
//! and three noise floors. No value may be 0.1 dB off and none may appear for a
//! harmonic that is not there.
use super::super::floor_tests::{sweep_at, ticket_at};
use super::*;
use crate::measure_probe_response::{QuietFloor, SweepNoiseFloor};
use std::num::NonZeroU64;

#[path = "sweep_periodic_truth_tests.rs"]
mod periodic;

const RATES: [u32; 6] = [44_100, 48_000, 88_200, 96_000, 176_400, 192_000];
const LEVELS: [f64; 3] = [-6., -18., -30.];
const NOISE: [Option<f64>; 3] = [None, Some(-100.), Some(-80.)];
const CASES: [&str; 24] = [
    "tanh1",
    "tanh3",
    "tanh12",
    "asym1",
    "asym3",
    "asym12",
    "clip",
    "oneclip",
    "half",
    "q16",
    "q12",
    "preEQ_clip",
    "postEQ_clip",
    "preHP_clip",
    "postHP_clip",
    "q3",
    "h2_70",
    "h3_80",
    "delay512",
    "polarity",
    "gain6",
    "identity",
    "cubic",
    "softclip",
];
/// Values the separate calculation gives on the same processings under the
/// same conditions as the product (no noise, then -100 dBFS), and the share of
/// them this reading must reach. The calculation is the same local least squares
/// with the sweep and the output rounded to f32, as the plugin receives them
/// (in f64 it counts 11,993: what f32 rounding adds hides small harmonics), and
/// without the harmonics above the excited band, which the product does not
/// show.
const ORACLE: [usize; 2] = [11_557, 7_349];
const SHARE: f64 = 0.98;

fn shape(name: &str, x: f64, a: f64) -> f64 {
    let drive = |k: f64| (k * x).tanh() / k;
    let offset = |k: f64| ((k * (x + 0.15)).tanh() - (k * 0.15).tanh()) / k;
    let step = |bits: i32| (x * 2_f64.powi(bits - 1)).round_ties_even() / 2_f64.powi(bits - 1);
    match name {
        "tanh1" => drive(1.),
        "tanh3" => drive(3.),
        "tanh12" => drive(12.),
        "asym1" => offset(1.),
        "asym3" => offset(3.),
        "asym12" => offset(12.),
        "clip" | "preEQ_clip" | "postEQ_clip" | "preHP_clip" | "postHP_clip" => {
            x.clamp(-0.15, 0.15)
        }
        "oneclip" => x.min(0.15),
        "half" => x.max(0.),
        "q16" => step(16),
        "q12" => step(12),
        "q3" => step(3),
        "h2_70" => x + 2. * 10_f64.powf(-70. / 20.) / a * x * x,
        "h3_80" => x + 4. * 10_f64.powf(-80. / 20.) / (a * a) * x * x * x,
        "polarity" => -x,
        "gain6" => 10_f64.powf(-6. / 20.) * x,
        "cubic" => x + 0.3 * x * x * x,
        "softclip" => x / (1. + x.abs()),
        _ => x,
    }
}

/// First order Butterworth (bilinear): (b0, b1, a1), for the filtered cases.
fn filter(name: &str, fs: f64) -> Option<(f64, f64, f64)> {
    let high = name.contains("HP");
    if !(high || name.contains("EQ")) {
        return None;
    }
    let k = (PI * if high { 500. } else { 2500. } / fs).tan();
    let b0 = if high { 1. } else { k } / (1. + k);
    Some((b0, if high { -b0 } else { b0 }, (k - 1.) / (k + 1.)))
}

fn filtered(f: (f64, f64, f64), input: &[f64]) -> Vec<f64> {
    let (mut x1, mut y1) = (0., 0.);
    input
        .iter()
        .map(|&x| {
            y1 = f.0 * x + f.1 * x1 - f.2 * y1;
            x1 = x;
            y1
        })
        .collect()
}

fn response(f: (f64, f64, f64), hz: f64, fs: f64) -> Complex<f64> {
    let z = Complex::from_polar(1., -2. * PI * hz / fs);
    (f.0 + f.1 * z) / (1. + f.2 * z)
}

/// Amplitudes of harmonics 1 to 5 of a steady sine at `hz`.
fn truth(name: &str, a: f64, hz: f64, fs: f64) -> [f64; 5] {
    const M: usize = 16_384;
    let f = filter(name, fs);
    let (mut size, mut angle) = (a, 0.);
    if let Some(f) = f.filter(|_| name.starts_with("pre")) {
        let h = response(f, hz, fs);
        (size, angle) = (a * h.norm(), h.arg());
    }
    let mut y: Vec<_> = (0..M)
        .map(|i| {
            let x = size * (2. * PI * i as f64 / M as f64 + angle).sin();
            Complex::new(shape(name, x, a), 0.)
        })
        .collect();
    FftPlanner::<f64>::new().plan_fft_forward(M).process(&mut y);
    std::array::from_fn(|k| {
        let post = f.filter(|_| name.starts_with("post")).map_or(1., |f| {
            response(f, ((k + 1) as f64 * hz).min(fs / 2.), fs).norm()
        });
        y[k + 1].norm() * 2. / M as f64 * post
    })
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

#[derive(Default)]
struct Count {
    values: usize,
    wrong: Vec<String>,
    lines: Vec<String>,
    /// Lowest frequency with a value at the highest rate.
    lowest_top_rate: Option<f64>,
}

fn case(rate: u32, level: f64, noise: Option<f64>, index: usize, count: &mut Count) {
    let (name, fs) = (CASES[index], f64::from(rate));
    let a = 10_f64.powf(level / 20.);
    let sweep = sweep_at(rate);
    let peak = sweep.iter().fold(0.0_f64, |p, x| p.max(f64::from(x.abs())));
    let pre: Vec<f32> = sweep
        .iter()
        .map(|&x| (f64::from(x) / peak * a) as f32)
        .collect();
    let mut x: Vec<f64> = pre.iter().map(|&v| f64::from(v)).collect();
    let f = filter(name, fs);
    if let Some(f) = f.filter(|_| name.starts_with("pre")) {
        x = filtered(f, &x);
    }
    let mut y: Vec<f64> = x.iter().map(|&v| shape(name, v, a)).collect();
    if let Some(f) = f.filter(|_| name.starts_with("post")) {
        y = filtered(f, &y);
    }
    let rms = noise.map_or(0., |db| 10_f64.powf(db / 20.));
    let floor = noise.map_or_else(
        || SweepNoiseFloor::from_quiet([[QuietFloor::VerifiedZero; 2]; 3]).unwrap(),
        |_| {
            // The noise is the path's own: the sweep that is sent has none.
            let n = f64::from(crate::measure_probe_signal::RESPONSE_FRAMES);
            let heard = QuietFloor::Measured(rms / n.sqrt());
            SweepNoiseFloor::from_quiet([[QuietFloor::VerifiedZero, heard]; 3]).unwrap()
        },
    );
    let Some(tolerance) = inverse_floor(&pre, rate, floor) else {
        return;
    };
    let mut random = Random(0x9e37_79b9_7f4a_7c15 ^ (u64::from(rate) * 31 + index as u64));
    let ticket = ticket_at(rate);
    let parts = [1, 2, 3].map(|id| {
        let mut with = |v: f64| (v + if rms > 0. { rms * random.gauss() } else { 0. }) as f32;
        let post: Vec<f32> = y.iter().map(|&v| with(v)).collect();
        let quiet: Vec<f32> = (0..rate as usize / 2).map(|_| with(0.)).collect();
        let id = NonZeroU64::new(id).unwrap();
        let take = Take::from_aligned_capture(ticket, id, &pre, &post, rate, 0.0, floor).unwrap();
        let outside = Outside {
            after: &[],
            quiet: &quiet,
        };
        Separated::from_measured(&take, rate, tolerance)
            .and_then(|p| p.with_reference(&pre, floor, outside))
    });
    let [Some(p), Some(q), Some(r)] = parts else {
        return;
    };
    let rows = repeated_orders_with_floor(&[p, q, r]).unwrap().rows;
    for (row, hz) in rows.iter().zip(FREQ) {
        for (j, value) in row.iter().enumerate() {
            let Repeatability::Measured { db, .. } = *value else {
                continue;
            };
            let m = j + 2;
            let true_sizes = truth(name, a, hz, fs);
            let known = (true_sizes[m - 1] > 1e-9)
                .then(|| 20. * (true_sizes[m - 1] / true_sizes[0].max(1e-14)).log10());
            count.values += 1;
            if rate == 192_000 {
                count.lowest_top_rate = Some(count.lowest_top_rate.map_or(hz, |v| v.min(hz)));
            }
            let line =
                format!("HN\t{rate}\t{level}\t{name}\t{noise:?}\t{hz}\t{m}\t{known:?}\t{db}");
            if !known.is_some_and(|t| (db - t).abs() <= 0.1) {
                count.wrong.push(line.clone());
            }
            count.lines.push(line);
        }
    }
}

fn run(rates: &[u32], levels: &[f64], noise: Option<f64>) -> Count {
    let counts: Vec<Count> = std::thread::scope(|scope| {
        let threads: Vec<_> = (0..4)
            .map(|worker| {
                scope.spawn(move || {
                    let mut count = Count::default();
                    let mut at = 0;
                    for &rate in rates {
                        for &level in levels {
                            for index in 0..CASES.len() {
                                if at % 4 == worker {
                                    case(rate, level, noise, index, &mut count);
                                }
                                at += 1;
                            }
                        }
                    }
                    count
                })
            })
            .collect();
        threads.into_iter().map(|t| t.join().unwrap()).collect()
    });
    counts.into_iter().fold(Count::default(), |mut all, c| {
        all.values += c.values;
        all.wrong.extend(c.wrong);
        all.lines.extend(c.lines);
        all.lowest_top_rate = [all.lowest_top_rate, c.lowest_top_rate]
            .into_iter()
            .flatten()
            .min_by(f64::total_cmp);
        all
    })
}

/// One rate, level and noise by default; KIRIN_FULL_TRUTH=1 runs all of them.
#[test]
fn local_harmonics_are_right_or_absent() {
    let full = std::env::var_os("KIRIN_FULL_TRUTH").is_some();
    let (rates, levels): (&[u32], &[f64]) = if full {
        (&RATES, &LEVELS)
    } else {
        (&[48_000], &[-18.])
    };
    let mut wrong = Vec::new();
    let mut values = Vec::new();
    for noise in NOISE.into_iter().take(if full { 3 } else { 1 }) {
        let count = run(rates, levels, noise);
        println!(
            "LOCAL\t{noise:?}\tvalues {}\twrong {}",
            count.values,
            count.wrong.len()
        );
        if std::env::var_os("KIRIN_TRUTH_ROWS").is_some() {
            count.lines.iter().for_each(|l| println!("{l}"));
        }
        println!("LOWEST192\t{noise:?}\t{:?}", count.lowest_top_rate);
        if full && noise.is_none() {
            assert!(count.lowest_top_rate.is_some_and(|hz| hz <= 80.));
        }
        values.push(count.values);
        wrong.extend(count.wrong);
    }
    assert!(
        wrong.is_empty(),
        "{} wrong: {:#?}",
        wrong.len(),
        &wrong[..wrong.len().min(40)]
    );
    if full {
        for (got, oracle) in values.iter().zip(ORACLE) {
            assert!(*got as f64 >= SHARE * oracle as f64, "{values:?}");
        }
    } else {
        assert!(values[0] > 0);
    }
}
