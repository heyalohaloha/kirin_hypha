//! SMPTE local amplitude-envelope guard, never used for TWIN.
//! Only the last three 150 ms read windows, excluding the final 100 ms. Fixed 600 Hz envelope band,
//! one 60 Hz cycle, half-cycle stride, 20 maximum effective samples.
use rustfft::{num_complex::Complex64, FftPlanner};
use std::f64::consts::TAU;
#[derive(Clone, Copy, Debug, PartialEq)]
pub(super) enum Witness {
    Stable,
    Moved { low: f64, high: f64 },
    Insufficient,
}
pub(super) fn classify(post: &[f64], fs: f64, limit: f64) -> Witness {
    let n = post.len();
    if !fs.is_finite()
        || fs.fract() != 0.
        || n as f64 * 20. != fs * 9.
        || n < 16_000
        || !(fs as usize).is_multiple_of(60)
        || !limit.is_finite()
        || limit <= 0.
        || post.iter().any(|v| !v.is_finite())
    {
        return Witness::Insufficient;
    }
    let mut fft = FftPlanner::<f64>::new();
    let mut z: Vec<_> = post.iter().map(|&v| Complex64::new(v, 0.)).collect();
    fft.plan_fft_forward(n).process(&mut z);
    let mut band = vec![Complex64::default(); n];
    let carrier = (7000. * n as f64 / fs).round() as usize;
    let half = (600. * n as f64 / fs).round() as usize;
    if carrier <= half || carrier + half >= n / 2 {
        return Witness::Insufficient;
    }
    band[..=half].copy_from_slice(&z[carrier..=carrier + half]);
    band[n - half..].copy_from_slice(&z[carrier - half..carrier]);
    fft.plan_fft_inverse(n).process(&mut band);
    let envelope: Vec<_> = band.into_iter().map(|v| 2. * v.norm() / n as f64).collect();
    let width = fs as usize / 60;
    let stride = width / 2;
    let basis: Vec<[f64; 10]> = (0..width)
        .map(|i| {
            std::array::from_fn(|j| {
                let angle = TAU * (j / 2 + 1) as f64 * i as f64 / width as f64;
                if j % 2 == 0 {
                    angle.sin()
                } else {
                    angle.cos()
                }
            })
        })
        .collect();
    let (mut lo, mut hi, mut max_sigma) = (f64::INFINITY, f64::NEG_INFINITY, 0_f64);
    for y in envelope.windows(width).step_by(stride) {
        let mean = y.iter().sum::<f64>() / width as f64;
        if !mean.is_finite() || mean <= 1e-30 {
            return Witness::Insufficient;
        }
        let mut c = [0.; 10];
        for (&v, b) in y.iter().zip(&basis) {
            for j in 0..10 {
                c[j] += v * b[j];
            }
        }
        c.iter_mut().for_each(|v| *v *= 2. / width as f64);
        let depth = c[..4].iter().map(|v| v * v).sum::<f64>().sqrt() / mean;
        let residual = y
            .iter()
            .zip(&basis)
            .map(|(&v, b)| {
                let e = v - mean - c.iter().zip(b).map(|(a, b)| a * b).sum::<f64>();
                e * e
            })
            .sum::<f64>();
        let sigma = (residual / width as f64).sqrt() / mean;
        if !depth.is_finite()
            || !sigma.is_finite()
            || depth <= (1. / 4_194_304_f64).max(6.4 * sigma)
        {
            return Witness::Insufficient;
        }
        let db = 20. * depth.log10();
        let sd =
            20. / std::f64::consts::LN_10 * sigma / depth / (width as f64 / 2.).min(20.).sqrt();
        lo = lo.min(db);
        hi = hi.max(db);
        max_sigma = max_sigma.max(sd);
    }
    if hi - lo > limit + 6.4 * max_sigma {
        Witness::Moved { low: lo, high: hi }
    } else {
        Witness::Stable
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn last_three_windows_only_release_is_not_motion() {
        for rate in [44100_u32, 48000, 88200, 96000, 176400, 192000] {
            let fs = f64::from(rate);
            for phase in 0..8 {
                let lp = f64::from(phase) * std::f64::consts::PI / 4.;
                let hp = 0.13 * f64::from(phase);
                let y: Vec<_> = (rate * 9 / 20..rate * 9 / 10)
                    .map(|i| {
                        let t = f64::from(i) / fs;
                        let l = TAU * 60. * t + lp;
                        let h = TAU * 7000. * t + hp;
                        let d = 0.03 * (1. + 1.2 * (-t / 0.1).exp());
                        f64::from((0.25 * l.sin() + 0.0625 * (1. + d * l.sin()) * h.sin()) as f32)
                    })
                    .collect();
                assert_eq!(classify(&y, fs, 0.5), Witness::Stable, "{rate} {phase}");
            }
        }
    }
}
