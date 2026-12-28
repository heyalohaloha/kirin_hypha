//! Seven processings with a known answer, judged as a level point is in the
//! product: three takes of one second, three windows each. A number further
//! than 0.02 dB (plus 0.01 dB of noise scatter) from where the level ends is
//! wrong; an ordinary processing must still get its number.
use super::gain_judgement::{judge_gain, Unrested};
use super::harmonics::Repeatability;
use super::level_frequency::{GridKey, GridPoint};
use std::f64::consts::{PI, TAU};

/// Rows per processing. `KIRIN_TRUTH_SEEDS=240` runs the full table.
fn seeds() -> u64 {
    std::env::var("KIRIN_TRUTH_SEEDS")
        .ok()
        .and_then(|v| v.parse().ok())
        .unwrap_or(48)
}

struct Rng(u64);
impl Rng {
    fn unit(&mut self) -> f64 {
        self.0 ^= self.0 << 13;
        self.0 ^= self.0 >> 7;
        self.0 ^= self.0 << 17;
        (self.0 >> 11) as f64 / (1u64 << 53) as f64
    }
    fn between(&mut self, low: f64, high: f64) -> f64 {
        low + (high - low) * self.unit()
    }
    fn normal(&mut self) -> f64 {
        (-2. * self.unit().max(1e-12).ln()).sqrt() * (TAU * self.unit()).cos()
    }
}

fn amplitude(db: f64) -> f64 {
    10f64.powf(db / 20.)
}

#[derive(Clone, Copy, PartialEq)]
enum Process {
    Straight,
    Saturation,
    Compressor,
    Hum,
    Noise,
    TwoReturns,
    Wobble,
}

/// What one seed sends and gets back, and the gain it ends at. `None`: the
/// level never stops moving, so there is no one gain.
struct Case {
    rate: f64,
    hz: f64,
    pre: Vec<f64>,
    posts: [Vec<f64>; 3],
    truth: Option<f64>,
}

/// Gain at the tone by correlation over whole periods at the end of `x`,
/// sharing nothing with the product's fit.
fn end_gain(pre: &[f64], post: &[f64], rate: f64, hz: f64) -> f64 {
    let periods = (0.2 * hz).floor();
    let n = (periods * rate / hz).round() as usize;
    let tone = |x: &[f64]| {
        let (mut c, mut s) = (0., 0.);
        for (i, v) in x[x.len() - n..].iter().enumerate() {
            let w = TAU * hz * i as f64 / rate;
            c += v * w.cos();
            s += v * w.sin();
        }
        f64::hypot(c, s)
    };
    20. * (tone(post) / tone(pre)).log10()
}

/// Feed-forward peak compressor.
fn compress(x: &[f64], rate: f64, attack: f64, release: f64) -> Vec<f64> {
    let (up, down) = (
        (-1. / (attack * rate)).exp(),
        (-1. / (release * rate)).exp(),
    );
    let (threshold, ratio) = (-30., 4.);
    let mut held = 0.0_f64;
    x.iter()
        .map(|&v| {
            let k = if v.abs() > held { up } else { down };
            held = k * held + (1. - k) * v.abs();
            let over = (20. * held.max(1e-12).log10() - threshold).max(0.);
            v * amplitude(-over * (1. - 1. / ratio))
        })
        .collect()
}

fn case(process: Process, seed: u64) -> Case {
    let mut r = Rng(seed.wrapping_mul(0x9e37_79b9_7f4a_7c15) | 1);
    let rate = [44_100., 48_000., 96_000., 192_000.][(seed % 4) as usize];
    let hz = [100., 251., 1000., 8000.][((seed / 4) % 4) as usize];
    let level = amplitude(r.between(-30., -3.));
    let gain = r.between(-12., 6.);
    let n = rate as usize;
    let phase = r.between(0., TAU);
    let pre: Vec<f64> = (0..n)
        .map(|i| level * (TAU * hz * i as f64 / rate + phase).sin())
        .collect();
    let floor = |r: &mut Rng, low, high| amplitude(r.between(low, high));
    let mut noise = floor(&mut r, -130., -100.);
    let at = |i: usize| i as f64 / rate;
    let (mut post, truth): (Vec<f64>, Option<f64>) = match process {
        Process::Straight => (
            pre.iter().map(|v| v * amplitude(gain)).collect(),
            Some(gain),
        ),
        Process::Noise => {
            noise = floor(&mut r, -110., -30.);
            (
                pre.iter().map(|v| v * amplitude(gain)).collect(),
                Some(gain),
            )
        }
        Process::Saturation => {
            let drive = r.between(0.5, 12.);
            let out: Vec<f64> = pre.iter().map(|v| (drive * v).tanh() / drive).collect();
            let truth = end_gain(&pre, &out, rate, hz);
            (out, Some(truth))
        }
        Process::Compressor => {
            let (attack, release) = (r.between(0.001, 0.05), r.between(0.05, 1.0));
            let long: Vec<f64> = (0..6 * n)
                .map(|i| level * (TAU * hz * i as f64 / rate + phase).sin())
                .collect();
            let out = compress(&long, rate, attack, release);
            let truth = end_gain(&long, &out, rate, hz);
            (out[..n].to_vec(), Some(truth))
        }
        Process::Hum => {
            let mains = if seed.is_multiple_of(3) { 60. } else { 50. };
            let hum = floor(&mut r, -90., -30.);
            let start = r.between(0., TAU);
            let out = pre
                .iter()
                .enumerate()
                .map(|(i, v)| v * amplitude(gain) + hum * (TAU * mains * at(i) + start).sin())
                .collect();
            (out, Some(gain))
        }
        Process::TwoReturns => {
            let sign = if seed.is_multiple_of(2) { 1. } else { -1. };
            let (fast, slow) = (sign * r.between(0.1, 3.), sign * r.between(0.05, 1.5));
            let out = pre
                .iter()
                .enumerate()
                .map(|(i, v)| {
                    let g = gain + fast * (-at(i) / 0.06).exp() + slow * (-at(i) / 10.).exp();
                    v * amplitude(g)
                })
                .collect();
            (out, Some(gain))
        }
        Process::Wobble => {
            let out = pre
                .iter()
                .enumerate()
                .map(|(i, v)| v * amplitude(gain + 0.2 * (2. * PI * at(i) + phase * 1.7).sin()))
                .collect();
            (out, None)
        }
    };
    let posts = [0, 1, 2].map(|_| {
        post.iter()
            .map(|v| v + noise * r.normal())
            .collect::<Vec<f64>>()
    });
    post.clear();
    Case {
        rate,
        hz,
        pre,
        posts,
        truth,
    }
}

#[derive(Default, Debug)]
struct Count {
    number: u32,
    wrong: u32,
    varying: u32,
    settling: u32,
    noise: u32,
    worst: f64,
}

/// One level point, judged as the product does, added to the count.
fn judge(
    count: &mut Count,
    pre: &[f64],
    posts: &[Vec<f64>; 3],
    rate: f64,
    hz: f64,
    truth: Option<f64>,
) {
    let mut point = GridPoint {
        key: GridKey {
            bin: hz as usize,
            input_mdbfs: -18_000,
        },
        hz,
        measured_pre_peak_dbfs: -18.,
        gain: Repeatability::NotMeasured,
        thd: Repeatability::NotMeasured,
        thd_limit_db: None,
        unrested: None,
    };
    let posts = [0, 1, 2].map(|i| posts[i].as_slice());
    judge_gain(&mut point, [pre; 3], posts, rate);
    match (point.gain, point.unrested) {
        (Repeatability::Measured { db, .. }, None) => {
            count.number += 1;
            let error = truth.map_or(f64::INFINITY, |t| (db - t).abs());
            count.worst = count.worst.max(error);
            count.wrong += u32::from(error > 0.03);
        }
        (_, Some(Unrested::Noise)) => count.noise += 1,
        (_, Some(Unrested::StillSettling)) => count.settling += 1,
        (Repeatability::Varying { .. }, None) => count.varying += 1,
        other => panic!("{other:?}"),
    }
}

fn run(process: Process) -> Count {
    let mut count = Count::default();
    for seed in 1..=seeds() {
        let c = case(process, seed);
        let posts = &c.posts;
        judge(&mut count, &c.pre, posts, c.rate, c.hz, c.truth);
    }
    count
}

fn checked(name: &str, process: Process, least_numbers: u64) {
    let c = run(process);
    println!("{name}\trows {}\t{c:?}", seeds());
    assert_eq!(c.wrong, 0, "{name}: {c:?}");
    assert!(u64::from(c.number) >= least_numbers, "{name}: {c:?}");
}

#[test]
fn straight_path_has_its_number() {
    checked("straight", Process::Straight, seeds() * 9 / 10);
}

#[test]
fn saturation_has_its_number() {
    checked("tanh", Process::Saturation, seeds() * 9 / 10);
}

#[test]
fn compressor_has_no_wrong_number() {
    checked("compressor", Process::Compressor, seeds() * 3 / 10);
}

#[test]
fn mains_hum_has_no_wrong_number() {
    checked("hum", Process::Hum, seeds() * 3 / 10);
}

#[test]
fn noise_has_no_wrong_number() {
    checked("noise", Process::Noise, seeds() / 10);
}

#[test]
fn a_fast_and_a_ten_second_return_have_no_wrong_number() {
    checked("two_returns", Process::TwoReturns, 0);
}

#[test]
fn a_wobble_is_never_one_number() {
    checked("wobble", Process::Wobble, 0);
}

/// How quiet a straight path has to be to get its number: level and noise
/// floor fixed, so the share of numbers can be read off per floor.
#[test]
fn noise_floor_table_has_no_wrong_number() {
    for level_dbfs in [-18.0_f64, -42.] {
        for floor_dbfs in [-120.0_f64, -110., -100., -90., -80., -70.] {
            let mut count = Count::default();
            for seed in 1..=seeds() {
                let mut r = Rng(seed.wrapping_mul(0x9e37_79b9_7f4a_7c15) | 1);
                let (rate, hz) = (48_000.0_f64, 1000.0);
                let phase = r.between(0., TAU);
                let pre: Vec<f64> = (0..48_000)
                    .map(|i| amplitude(level_dbfs) * (TAU * hz * f64::from(i) / rate + phase).sin())
                    .collect();
                let posts = [0, 1, 2].map(|_| {
                    pre.iter()
                        .map(|v| v + amplitude(floor_dbfs) * r.normal())
                        .collect::<Vec<f64>>()
                });
                judge(&mut count, &pre, &posts, rate, hz, Some(0.));
            }
            println!(
                "floor\tlevel {level_dbfs}\tnoise {floor_dbfs}\trows {}\t{count:?}",
                seeds()
            );
            assert_eq!(count.wrong, 0, "{count:?}");
        }
    }
}
