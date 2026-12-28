//! Test-only independent finite-file oracle; NO product DSP calls.
use super::noise::Noise;
use rustfft::{num_complex::Complex64, FftPlanner};
use sha2::{Digest, Sha256};
use std::{
    env, fs,
    io::{BufRead, BufReader, Write},
    path::PathBuf,
};
pub(super) fn pink(rate: usize) -> Vec<[f32; 2]> {
    let n = rate * 6;
    let m = n / 2;
    let mut rng = Noise::new((1832 + rate) as u64);
    let mut z = vec![Complex64::new(0., 0.); n];
    for item in &mut z[..=m] {
        item.re = rng.gaussian();
    }
    for item in &mut z[..=m] {
        item.im = rng.gaussian();
    }
    z[0] = Complex64::new(0., 0.);
    for k in 1..=m {
        z[k] /= (k as f64 / 6.).sqrt();
        if k < m {
            z[n - k] = z[k].conj();
        }
    }
    z[m].im = 0.;
    FftPlanner::new().plan_fft_inverse(n).process(&mut z);
    let rms = (z.iter().map(|q| q.re * q.re).sum::<f64>() / n as f64).sqrt();
    let a = z
        .iter()
        .map(|v| (0.06 * v.re / rms) as f32)
        .collect::<Vec<_>>();
    (0..n).map(|i| [a[i], a[(i + n - 37) % n]]).collect()
}
fn i0(x: f64) -> f64 {
    let mut sum = 1.;
    let mut term = 1.;
    for k in 1..=40 {
        term *= x * x / (4. * (k * k) as f64);
        sum += term;
    }
    sum
}
fn tp_kernel() -> [f64; 161] {
    let mut h = [0.; 161];
    let pi = std::f64::consts::PI;
    let norm = i0(12.);
    for (i, v) in h.iter_mut().enumerate() {
        let k = i as f64 - 80.;
        let u = k / 8.;
        let sinc = if u == 0. {
            1.
        } else {
            (pi * u).sin() / (pi * u)
        };
        *v = sinc * i0(12. * (1. - (k / 80.).powi(2)).max(0.).sqrt()) / norm;
    }
    let total = h.iter().sum::<f64>() / 8.;
    for v in &mut h {
        *v /= total;
    }
    h
}
fn tp_at(x: &[[f64; 2]], h: &[f64; 161], j: usize) -> f64 {
    let center = j / 8;
    let mut v = [0.; 2];
    let last = (center + 10).min(x.len() - 1);
    for (k, sample) in x
        .iter()
        .enumerate()
        .take(last + 1)
        .skip(center.saturating_sub(10))
    {
        let index = j as isize - 8 * k as isize + 80;
        if !(0..=160).contains(&index) {
            continue;
        }
        for c in 0..2 {
            v[c] += sample[c] * h[index as usize];
        }
    }
    v[0].abs().max(v[1].abs())
}
fn db(v: f64) -> Option<f64> {
    (v > 0.).then(|| 20. * v.log10())
}
fn filtered_power(x: &[[f64; 2]], coeff: &[[f64; 6]]) -> Vec<f64> {
    let mut st = [[[0.; 4]; 2]; 2];
    x.iter()
        .map(|pair| {
            let mut out = *pair;
            for (j, c) in coeff.iter().enumerate() {
                for ch in 0..2 {
                    let [x1, x2, y1, y2] = st[j][ch];
                    let v = out[ch];
                    let y = (c[0] * v + c[1] * x1 + c[2] * x2 - c[4] * y1 - c[5] * y2) / c[3];
                    st[j][ch] = [v, x1, y, y1];
                    out[ch] = y;
                }
            }
            out[0] * out[0] + out[1] * out[1]
        })
        .collect()
}
#[test]
#[ignore = "independent TP 8x, pink RNG and 10ms M reference; supervisor only"]
fn n1835_level_independent() {
    let rate: usize = env::var("KIRIN_N1835_RATE").unwrap().parse().unwrap();
    let name = env::var("KIRIN_N1835_RECIPE").unwrap();
    let dir = PathBuf::from(env::var_os("KIRIN_N1835_PCM").unwrap());
    let source = env::var_os("KIRIN_N1835_LEVEL_INDEPENDENT_TSV").unwrap();
    let mut coeff = Vec::new();
    for row in BufReader::new(fs::File::open(env::var_os("KIRIN_N1835_K_COEFF").unwrap()).unwrap())
        .lines()
        .skip(1)
    {
        let row = row.unwrap();
        let c: Vec<_> = row.split('\t').collect();
        if c[0].parse::<usize>().unwrap() == rate {
            assert_eq!(c[1].parse::<usize>().unwrap(), coeff.len());
            coeff.push(std::array::from_fn(|i| c[i + 2].parse::<f64>().unwrap()));
        }
    }
    assert_eq!(coeff.len(), 2);
    let h = tp_kernel();
    let mut out = fs::File::create(env::var_os("KIRIN_N1835_OUTPUT").unwrap()).unwrap();
    writeln!(
        out,
        "rate\trecipe\trole\tsecond\tmetric\texpected\tindependent_rust\terror\tstatus"
    )
    .unwrap();
    let pink = if name == "pink" {
        Some(pink(rate))
    } else {
        None
    };
    let mut count = 0;
    let mut bad = 0;
    for role in ["PRE", "POST"] {
        let raw = fs::read(dir.join(format!("{role}.f32"))).unwrap();
        let sha = format!("{:x}", Sha256::digest(&raw));
        assert_eq!(raw.len(), rate * 6 * 2 * 4);
        let x = raw
            .as_chunks::<8>()
            .0
            .iter()
            .map(|q| {
                [
                    f64::from(f32::from_le_bytes(q[0..4].try_into().unwrap())),
                    f64::from(f32::from_le_bytes(q[4..8].try_into().unwrap())),
                ]
            })
            .collect::<Vec<_>>();
        if let Some(model) = &pink {
            for (a, b) in model.iter().zip(&x) {
                for ch in 0..2 {
                    let v = if role == "PRE" {
                        a[ch]
                    } else {
                        (f64::from(a[ch]) * 10_f64.powf(-6. / 20.)) as f32
                    };
                    assert!(
                        (f64::from(v) - b[ch]).abs() <= 2e-8,
                        "pink independently synthesized"
                    );
                }
            }
        }
        let p = filtered_power(&x, &coeff);
        let mut max_m = [None; 6];
        let mut mx = 0.0_f64;
        let mut end = rate * 4 / 10;
        for (i, slot) in max_m.iter_mut().enumerate() {
            while end <= (i + 1) * rate {
                mx = mx
                    .max(p[end - rate * 4 / 10..end].iter().sum::<f64>() / (rate * 4 / 10) as f64);
                end += rate / 100;
            }
            if mx > 0. {
                let v = -0.691 + 10. * mx.log10();
                if v >= -70. {
                    *slot = Some(v);
                }
            }
        }
        let mut tp = [None; 6];
        let mut tp_max = [None; 6];
        let mut held = 0.0_f64;
        for sec in 1..=6 {
            let end = sec * rate * 8;
            let start = (sec - 1) * rate * 8;
            let mut current = 0.0_f64;
            for j in start..end {
                let v = tp_at(&x, &h, j);
                held = held.max(v);
                if j >= end - rate * 4 / 10 * 8 {
                    current = current.max(v);
                }
            }
            tp[sec - 1] = db(current);
            tp_max[sec - 1] = db(held);
        }
        for r in BufReader::new(fs::File::open(&source).unwrap())
            .lines()
            .skip(1)
        {
            let r = r.unwrap();
            let c: Vec<_> = r.split('\t').collect();
            if c[0].parse::<usize>().unwrap() != rate || c[1] != name || c[2] != role {
                continue;
            }
            assert_eq!(c[6], sha);
            count += 1;
            let sec = c[3].parse::<usize>().unwrap();
            let actual = match c[4] {
                "MAX_M10" => max_m[sec - 1],
                "TP8_M400" => tp[sec - 1],
                "TP8_MAX" => tp_max[sec - 1],
                _ => panic!("metric"),
            };
            let expected = c[5].parse::<f64>().ok();
            let err = actual.zip(expected).map(|(a, b)| (a - b).abs());
            let good = err.is_some_and(|e| e <= 1e-7) || actual.is_none() && expected.is_none();
            bad += usize::from(!good);
            writeln!(
                out,
                "{rate}\t{name}\t{role}\t{sec}\t{}\t{}\t{}\t{}\t{}",
                c[4],
                c[5],
                actual.map(|v| v.to_string()).unwrap_or_default(),
                err.map(|v| v.to_string()).unwrap_or_default(),
                if good { "PASS" } else { "FAIL" }
            )
            .unwrap();
        }
    }
    assert_eq!(count, 36);
    assert_eq!(bad, 0);
}
