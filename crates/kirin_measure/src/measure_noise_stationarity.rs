//! Quiet floor stationarity threshold for independently calibrated bandwidth.
//! Run only in measurement worker, not audio callback. No implied bandwidth
//! when the observation retains powers but not spectral shape.

/// Conservative upper standard deviation of a log-power estimate over one
/// fixed window. For Gaussian stationary noise, shape k=B*T; trigamma(k)
/// <= sum_i(1/(k+i)^2) + integral bound on the positive decreasing tail.
/// The caller must have independent bandwidth evidence.
pub fn window_sigma_db(bandwidth_hz: f64, seconds: f64) -> Option<f64> {
    let k = bandwidth_hz * seconds;
    if !bandwidth_hz.is_finite()
        || !seconds.is_finite()
        || bandwidth_hz <= 0.
        || seconds <= 0.
        || !k.is_finite()
        || k < 1.
    {
        return None;
    }
    let sum = (0..32)
        .map(|i| 1. / (k + f64::from(i)).powi(2))
        .sum::<f64>();
    let tail = k + 32.;
    let upper = sum + 1. / tail + 1. / tail.powi(2);
    Some(10. / std::f64::consts::LN_10 * upper.sqrt())
}
/// 4.8 standard deviations of a difference of two independent windows,
/// with the existing 1 dB minimum (supervisor 2026-12-23 23:18).
pub fn quiet_stationarity_limit_db(bandwidth_hz: f64, seconds: f64) -> Option<f64> {
    Some(1.0_f64.max(4.8 * 2_f64.sqrt() * window_sigma_db(bandwidth_hz, seconds)?))
}
pub fn four_windows_stationary(power: [f64; 4], bandwidth_hz: f64, seconds: f64) -> Option<bool> {
    let limit = quiet_stationarity_limit_db(bandwidth_hz, seconds)?;
    if power.iter().any(|p| !p.is_finite() || *p <= 0.) {
        return None;
    }
    let lo = power.iter().copied().fold(f64::INFINITY, f64::min);
    let hi = power.iter().copied().fold(f64::NEG_INFINITY, f64::max);
    Some(10. * (hi.log10() - lo.log10()) <= limit)
}

/// Effective independent sample count from all signed lags of the
/// zero-padded, biased autocorrelation. DC is removed; no observation is
/// fabricated for constant or missing/nonfinite input. Uses one FFT on the
/// measurement worker only; this function must not run in the audio callback.
pub fn effective_samples(samples: &[f64]) -> Option<f64> {
    use rustfft::{num_complex::Complex64, FftPlanner};
    let n = samples.len();
    if !(32..=1_048_576).contains(&n) || samples.iter().any(|x| !x.is_finite()) {
        return None;
    }
    let scale = samples.iter().map(|v| v.abs()).fold(0., f64::max);
    if scale <= 0. {
        return None;
    }
    let mean = samples.iter().map(|v| v / scale).sum::<f64>() / n as f64;
    let len = n.checked_mul(2)?.checked_next_power_of_two()?;
    let mut z = vec![Complex64::default(); len];
    for (out, &v) in z.iter_mut().zip(samples) {
        out.re = v / scale - mean;
    }
    let mut fft = FftPlanner::<f64>::new();
    fft.plan_fft_forward(len).process(&mut z);
    z.iter_mut()
        .for_each(|v| *v = Complex64::new(v.norm_sqr(), 0.));
    fft.plan_fft_inverse(len).process(&mut z);
    let r0 = z[0].re;
    if !r0.is_finite() || r0 <= 0. {
        return None;
    }
    let sum = 1. + 2. * z[1..n].iter().map(|v| (v.re / r0).powi(2)).sum::<f64>();
    let neff = n as f64 / sum;
    (neff.is_finite() && neff >= 1.).then_some(neff.min(n as f64))
}
/// The stationary test owns neither the audio callback nor the physical
/// receipt. Unknown or incomplete input never becomes an observed floor.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Stationarity {
    Stable,
    Moved,
    Insufficient,
}

/// Separate the exact coherent 50/60Hz families (up to harmonic 20), merge
/// overlapping bins. One 100 ms aperture at an integer-divisible rate.
// The loops index four windows and the line list by the same place.
#[allow(clippy::needless_range_loop)]
pub fn mains_and_noise_stationarity(windows: [&[f64]; 4], rate: u32) -> Stationarity {
    use rustfft::{num_complex::Complex64, FftPlanner};
    let n = rate as usize / 10;
    if rate < 8000
        || !rate.is_multiple_of(10)
        || windows
            .iter()
            .any(|w| w.len() != n || w.iter().any(|x| !x.is_finite()))
    {
        return Stationarity::Insufficient;
    }
    let mut lines: Vec<_> = (1..=20).flat_map(|i| [50 * i, 60 * i]).collect();
    lines.sort_unstable();
    lines.dedup();
    let count = lines.len();
    let mut values: [Vec<f64>; 4] = windows.map(|w| {
        let mean = w.iter().sum::<f64>() / n as f64;
        w.iter().map(|v| v - mean).collect()
    });
    let original = values
        .each_ref()
        .map(|v| v.iter().map(|x| x * x).sum::<f64>() / n as f64);
    let mut coeff: [Vec<[f64; 2]>; 4] = std::array::from_fn(|_| vec![[0.; 2]; count]);
    // Coherent integer cycles: orthogonal sine/cosine least squares.
    for (j, &freq) in lines.iter().enumerate() {
        for i in 0..n {
            let (sin, cos) =
                (std::f64::consts::TAU * f64::from(freq) * i as f64 / f64::from(rate)).sin_cos();
            for q in 0..4 {
                coeff[q][j][0] += values[q][i] * sin;
                coeff[q][j][1] += values[q][i] * cos;
            }
        }
        for c in &mut coeff {
            c[j][0] *= 2. / n as f64;
            c[j][1] *= 2. / n as f64;
        }
    }
    let mut residual = values.clone();
    for (j, &freq) in lines.iter().enumerate() {
        for i in 0..n {
            let (sin, cos) =
                (std::f64::consts::TAU * f64::from(freq) * i as f64 / f64::from(rate)).sin_cos();
            for q in 0..4 {
                residual[q][i] -= coeff[q][j][0] * sin + coeff[q][j][1] * cos;
            }
        }
    }
    let amp = coeff
        .each_ref()
        .map(|v| v.iter().map(|c| c[0].hypot(c[1])).collect::<Vec<_>>());
    let mut sigma: [Vec<f64>; 4] = std::array::from_fn(|_| vec![0.; count]);
    for (q, r) in residual.iter().enumerate() {
        let rms = (r.iter().map(|x| x * x).sum::<f64>() / n as f64).sqrt();
        let global = effective_samples(r).map_or(0., |ne| rms * (2. / ne).sqrt());
        let mut z: Vec<_> = r.iter().map(|&v| Complex64::new(v, 0.)).collect();
        FftPlanner::<f64>::new().plan_fft_forward(n).process(&mut z);
        for (j, &f) in lines.iter().enumerate() {
            let k = f as usize / 10;
            let mut sum = 0.;
            let mut bins = 0;
            for b in k.saturating_sub(4).max(1)..=(k + 4).min(n / 2 - 1) {
                if lines.binary_search(&((b * 10) as i32)).is_ok() {
                    continue;
                }
                sum += (2. * z[b].norm() / n as f64).powi(2);
                bins += 1;
            }
            let local = if bins == 0 {
                global
            } else {
                (sum / (2. * f64::from(bins))).sqrt()
            };
            sigma[q][j] = global.max(local);
        }
    }
    let mut keep = vec![false; count];
    let mut any_line = false;
    for (j, selected) in keep.iter_mut().enumerate() {
        let qualified = std::array::from_fn::<_, 4, _>(|q| amp[q][j] > 5. * sigma[q][j]);
        if qualified.iter().all(|v| !*v) {
            continue;
        }
        any_line = true;
        if qualified.iter().all(|v| *v) {
            *selected = true;
            let a = amp.each_ref().map(|v| v[j]);
            let hi = a.into_iter().fold(0., f64::max);
            let lo = a.into_iter().fold(f64::INFINITY, f64::min);
            if 20. * (hi / lo).log10() > 1. {
                return Stationarity::Moved;
            }
        } else {
            let low_bound = (0..4)
                .filter(|&q| qualified[q])
                .map(|q| amp[q][j] - 5. * sigma[q][j])
                .fold(0., f64::max);
            let high_bound = (0..4)
                .map(|q| amp[q][j] + 5. * sigma[q][j])
                .fold(f64::INFINITY, f64::min);
            if low_bound > high_bound * 10_f64.powf(1. / 20.) {
                return Stationarity::Moved;
            }
            // Not enough independent proof of a line in every window: retain
            // it in the noise residual, never subtract the unproved component.
        }
    }
    for (j, &freq) in lines.iter().enumerate() {
        if !keep[j] {
            continue;
        }
        for i in 0..n {
            let (sin, cos) =
                (std::f64::consts::TAU * f64::from(freq) * i as f64 / f64::from(rate)).sin_cos();
            for q in 0..4 {
                values[q][i] -= coeff[q][j][0] * sin + coeff[q][j][1] * cos;
            }
        }
    }
    let power = values
        .each_ref()
        .map(|r| r.iter().map(|x| x * x).sum::<f64>() / n as f64);
    // No measured residual below the finite-precision projection floor.
    // For a physically present, stable line only, that is not a moving noise.
    let tiny = std::array::from_fn::<_, 4, _>(|i| power[i] <= (original[i] * 1e-24).max(1e-40));
    if tiny.iter().all(|x| *x) {
        return if any_line {
            Stationarity::Stable
        } else {
            Stationarity::Insufficient
        };
    }
    if tiny.iter().any(|x| *x) {
        return Stationarity::Insufficient;
    }
    let Some(ne) = values
        .iter()
        .map(|x| effective_samples(x))
        .try_fold(f64::INFINITY, |a, b| b.map(|v| a.min(v)))
    else {
        return Stationarity::Insufficient;
    };
    match four_windows_stationary(power, ne / 2., 1.) {
        Some(true) => Stationarity::Stable,
        Some(false) => Stationarity::Moved,
        None => Stationarity::Insufficient,
    }
}
