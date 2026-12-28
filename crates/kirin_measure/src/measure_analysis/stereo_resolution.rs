//! Independent gain and phase resolution witnesses for a finite stereo sweep.
//! No new audio or change to captured data. The two masks never hide each other.
use rustfft::{num_complex::Complex64, FftPlanner};

#[derive(Clone, Copy, Debug)]
pub(super) struct Witness {
    pub gain: bool,
    pub phase: bool,
    pub tail_cut: bool,
}
pub(super) fn check(
    x: &[Complex64],
    y: &[Complex64],
    indexes: &[usize],
    fs: f64,
    source_floor: f64,
) -> Vec<Witness> {
    let n = x.len();
    let mut plan = FftPlanner::<f64>::new();
    let inv = plan.plan_fft_inverse(n);
    let fft = plan.plan_fft_forward(n);
    let mut h = vec![Complex64::default(); n];
    let mut unit = h.clone();
    for k in 1..n / 2 {
        let f = k as f64 * fs / n as f64;
        if f >= 10. && f < 0.45 * fs && x[k].norm() > 10. * source_floor {
            h[k] = y[k] / x[k];
            h[n - k] = h[k].conj();
            unit[k] = Complex64::new(1., 0.);
            unit[n - k] = unit[k];
        }
    }
    let freqs = indexes
        .iter()
        .map(|&k| k as f64 * fs / n as f64)
        .collect::<Vec<_>>();
    let mask = unit.iter().map(|x| x.re > 0.).collect::<Vec<_>>();
    let tail = crate::measure_probe_response::log_sweep::tail_witness::flags(&h, &mask, fs, &freqs);
    if crate::measure_cancel::cancelled() {
        return Vec::new();
    }
    inv.process(&mut h);
    if crate::measure_cancel::cancelled() {
        return Vec::new();
    }
    inv.process(&mut unit);
    let before = (0.42 * (n - 1) as f64 / (0.45 * fs / 10.).ln() * 2_f64.ln()).floor() as usize;
    let after = (n as f64 * 0.45).floor() as usize;
    let mut base = Vec::new();
    let mut output = vec![
        Witness {
            gain: true,
            phase: true,
            tail_cut: false
        };
        indexes.len()
    ];
    let edges = [
        (before, after),
        (before, after / 4),
        (before, after / 2),
        (before, (after as f64 / std::f64::consts::SQRT_2) as usize),
        (before / 2, after),
        ((before as f64 / std::f64::consts::SQRT_2) as usize, after),
    ];
    for (j, (left, right)) in edges.into_iter().enumerate() {
        let mut z = vec![Complex64::default(); n];
        let mut u = z.clone();
        for i in 0..=left + right {
            let p = i as isize - left as isize;
            let edge = (i as f64 / (left / 3).max(1) as f64)
                .min((left + right - i) as f64 / (right / 6).max(1) as f64)
                .min(1.);
            let w = 0.5 - 0.5 * (std::f64::consts::PI * edge).cos();
            let at = p.rem_euclid(n as isize) as usize;
            z[at] = h[at] * (w / n as f64);
            u[at] = unit[at] * (w / n as f64);
        }
        if crate::measure_cancel::cancelled() {
            return Vec::new();
        }
        fft.process(&mut z);
        if crate::measure_cancel::cancelled() {
            return Vec::new();
        }
        fft.process(&mut u);
        let values: Vec<_> = indexes
            .iter()
            .map(|&k| {
                let a = z.get(k).copied().unwrap_or_default();
                let b = u.get(k).copied().unwrap_or_default();
                let v = if b.norm() > 0.5 {
                    a / b
                } else {
                    Complex64::new(f64::NAN, f64::NAN)
                };
                (v.norm(), v.arg())
            })
            .collect();
        if j == 0 {
            base = values;
            continue;
        }
        for (i, ((a, b), (c, d))) in base.iter().zip(values).enumerate() {
            let f = indexes[i] as f64 * fs / n as f64;
            if !a.is_finite()
                || !c.is_finite()
                || *a <= 0.
                || c <= 0.
                || (20. * (*a / c).log10()).abs() > 0.05
            {
                output[i].gain = false;
            }
            let angle = (*b - d).sin().atan2((*b - d).cos()).abs();
            if !b.is_finite()
                || !d.is_finite()
                || angle * fs / (std::f64::consts::TAU * f) > 0.5_f64.max(fs / (360. * f))
            {
                output[i].phase = false;
            }
        }
    }
    for (i, _) in indexes.iter().enumerate() {
        if tail[i] != Some(false) {
            output[i].gain = false;
            output[i].phase = false;
            output[i].tail_cut = true;
        }
    }
    output
}

#[cfg(test)]
#[path = "stereo_resolution_tests.rs"]
mod tests;
