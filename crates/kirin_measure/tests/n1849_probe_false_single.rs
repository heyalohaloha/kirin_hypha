//! 帯ごとに本当に遅れが違う経路と雑音で、「1 つの遅れ」と答えないかを書き出す。
//! 真の広がりは設計した filter の式から出す（製品の読みを使わない）。
use kirin_measure::measure_probe_delay::{delay_reading, PilotTake};
use kirin_measure::measure_probe_gate::Route;
use kirin_measure::measure_probe_signal::{Probe, ProbePlan};
use std::f64::consts::{PI, TAU};

#[derive(Clone, Copy)]
struct Biquad {
    b: [f64; 3],
    a: [f64; 2],
}

fn biquad(b: [f64; 3], a: [f64; 3]) -> Biquad {
    Biquad {
        b: [b[0] / a[0], b[1] / a[0], b[2] / a[0]],
        a: [a[1] / a[0], a[2] / a[0]],
    }
}

fn rbj(kind: &str, fs: f64, hz: f64, q: f64, db: f64) -> Biquad {
    let w = TAU * hz / fs;
    let (c, al) = (w.cos(), w.sin() / (2. * q));
    let g = 10f64.powf(db / 40.);
    let a = [1. + al, -2. * c, 1. - al];
    match kind {
        "ap2" => biquad([1. - al, -2. * c, 1. + al], a),
        "lp" => biquad([(1. - c) / 2., 1. - c, (1. - c) / 2.], a),
        "hp" => biquad([(1. + c) / 2., -1. - c, (1. + c) / 2.], a),
        "peak" => biquad(
            [1. + al * g, -2. * c, 1. - al * g],
            [1. + al / g, -2. * c, 1. - al / g],
        ),
        "ap1" => {
            let t = (w / 2.).tan();
            let k = (t - 1.) / (t + 1.);
            biquad([k, 1., 0.], [1., k, 0.])
        }
        _ => unreachable!(),
    }
}

fn run(f: Biquad, x: &[f64]) -> Vec<f64> {
    let (mut z1, mut z2) = (0., 0.);
    x.iter()
        .map(|&v| {
            let y = f.b[0] * v + z1;
            z1 = f.b[1] * v - f.a[0] * y + z2;
            z2 = f.b[2] * v - f.a[1] * y;
            y
        })
        .collect()
}

/// A path is a sum of branches, each a delay and a chain of biquads.
type Path = Vec<(usize, Vec<Biquad>)>;

fn path(name: &str, fs: f64) -> Path {
    let us = |t: f64| (t * 1.0e-6 * fs).round() as usize;
    match name {
        "ap1_1k" => vec![(0, vec![rbj("ap1", fs, 1000., 0.707, 0.)])],
        "ap1_4k" => vec![(0, vec![rbj("ap1", fs, 4000., 0.707, 0.)])],
        "ap2_1k" => vec![(0, vec![rbj("ap2", fs, 1000., 0.707, 0.)])],
        "ap2_5k" => vec![(0, vec![rbj("ap2", fs, 5000., 0.707, 0.)])],
        "lr4_1k" | "lr4_1k_high_late" => {
            let lp = rbj("lp", fs, 1000., std::f64::consts::FRAC_1_SQRT_2, 0.);
            let hp = rbj("hp", fs, 1000., std::f64::consts::FRAC_1_SQRT_2, 0.);
            let late = if name == "lr4_1k" { 0 } else { us(100.) };
            vec![(0, vec![lp, lp]), (late, vec![hp, hp])]
        }
        "eq_peak400" => vec![(0, vec![rbj("peak", fs, 400., 2., 12.)])],
        "eq_peak2k" => vec![(0, vec![rbj("peak", fs, 2000., 1., 12.)])],
        "mix_2delays_50us" => vec![(0, vec![]), (us(50.), vec![])],
        "mix_2delays_500us" => vec![(0, vec![]), (us(500.), vec![])],
        _ => unreachable!(),
    }
}

/// Phase delay of the designed path in each of the three bands, in samples.
fn truth(p: &Path, fs: f64) -> [f64; 3] {
    let response = |hz: f64| {
        let w = TAU * hz / fs;
        let (mut re, mut im) = (0., 0.);
        for (delay, chain) in p {
            let (mut m, mut ph) = (1., -w * *delay as f64);
            for f in chain {
                let part = |c0: f64, c1: f64, c2: f64| {
                    let r = c0 + c1 * w.cos() + c2 * (2. * w).cos();
                    let i = -c1 * w.sin() - c2 * (2. * w).sin();
                    (r.hypot(i), i.atan2(r))
                };
                let n = part(f.b[0], f.b[1], f.b[2]);
                let d = part(1., f.a[0], f.a[1]);
                m *= n.0 / d.0;
                ph += n.1 - d.1;
            }
            re += m * ph.cos();
            im += m * ph.sin();
        }
        (re, im)
    };
    [(200., 800.), (800., 3200.), (3200., 12800.)].map(|(lo, hi): (f64, f64)| {
        // Weighted slope of the unwrapped phase over the band.
        let mut pts = Vec::new();
        let mut last: Option<f64> = None;
        for i in 0..400 {
            let hz = lo * (hi / lo).powf(f64::from(i) / 399.);
            let (re, im) = response(hz);
            let mut ph = im.atan2(re);
            if let Some(p) = last {
                ph = p + (ph - p).sin().atan2((ph - p).cos());
            }
            last = Some(ph);
            pts.push((TAU * hz / fs, ph, re.hypot(im)));
        }
        let w: f64 = pts.iter().map(|p| p.2).sum();
        let mx = pts.iter().map(|p| p.0 * p.2).sum::<f64>() / w;
        let my = pts.iter().map(|p| p.1 * p.2).sum::<f64>() / w;
        let den: f64 = pts.iter().map(|p| p.2 * (p.0 - mx).powi(2)).sum();
        -pts.iter()
            .map(|p| p.2 * (p.0 - mx) * (p.1 - my))
            .sum::<f64>()
            / den
    })
}

fn noise(seed: u64, n: usize, sigma: f64) -> Vec<f64> {
    let mut s = seed | 1;
    let mut next = move || {
        s ^= s << 13;
        s ^= s >> 7;
        s ^= s << 17;
        (s as f64 + 1.) / (u64::MAX as f64 + 2.)
    };
    (0..n)
        .map(|_| sigma * (-2. * next().ln()).sqrt() * (2. * PI * next()).cos())
        .collect()
}

#[test]
#[ignore = "false single delay table"]
fn n1849_probe_false_single() {
    let names = [
        "ap1_1k",
        "ap1_4k",
        "ap2_1k",
        "ap2_5k",
        "lr4_1k",
        "lr4_1k_high_late",
        "eq_peak400",
        "eq_peak2k",
        "mix_2delays_50us",
        "mix_2delays_500us",
    ];
    for rate in [44_100u32, 48_000, 88_200, 96_000, 176_400, 192_000] {
        let fs = f64::from(rate);
        let table = ProbePlan {
            rate_hz: rate,
            seed: 0,
            sync_peak_dbfs: Some(-60.),
            probe: Probe::Sine {
                hz: 1000.,
                frames: rate / 10,
                peak_dbfs: -18.,
            },
        }
        .build_offline()
        .unwrap();
        let pilot = table.samples()[..table.sync_frames()].to_vec();
        let apart = (fs / 96_000.).max(0.5);
        for (index, name) in names.iter().enumerate() {
            let p = path(name, fs);
            let bands = truth(&p, fs);
            let spread = bands.iter().fold(f64::MIN, |a, &b| a.max(b))
                - bands.iter().fold(f64::MAX, |a, &b| a.min(b));
            for (level, sigma) in [("none", 0.), ("-80", 1.0e-4), ("-60", 1.0e-3)] {
                for seed in 0..5u64 {
                    let mut clean = vec![0.; pilot.len() + 4096];
                    for (delay, chain) in &p {
                        let mut y: Vec<f64> = pilot.iter().map(|&v| f64::from(v)).collect();
                        y.resize(clean.len() - delay, 0.);
                        for &f in chain {
                            y = run(f, &y);
                        }
                        for (i, v) in y.iter().enumerate() {
                            clean[i + delay] += v;
                        }
                    }
                    let take = |k: u64| {
                        let n = noise(
                            (u64::from(rate) * 131 + index as u64 * 17 + seed * 3 + k)
                                .wrapping_mul(0x9E37_79B9_7F4A_7C15),
                            clean.len(),
                            sigma,
                        );
                        let y: Vec<f32> =
                            clean.iter().zip(n).map(|(a, b)| (a + b) as f32).collect();
                        let route = Route {
                            plan: 1,
                            prepare_epoch: 1,
                            exact_pair: 1,
                        };
                        PilotTake::from_capture(route, k + 1, rate, &pilot, &y, 4088).ok()
                    };
                    let reading = match [take(0), take(1), take(2)] {
                        [Some(a), Some(b), Some(c)] => delay_reading([a, b, c]).ok(),
                        _ => None,
                    };
                    let single = reading.as_ref().and_then(|r| r.single());
                    println!(
                        "FS\t{rate}\t{name}\t{level}\t{seed}\t{apart}\t{spread:.4}\t{:.4}\t{:.4}\t{:.4}\t{}\t{}",
                        bands[0],
                        bands[1],
                        bands[2],
                        single.map_or("none".into(), |v| format!("{v:.4}")),
                        reading.map_or("no_reading".into(), |r| format!(
                            "unread={} varying={} two={}",
                            r.frequency_unread, r.frequency_varying, r.two_arrivals
                        )),
                    );
                }
            }
        }
    }
}
