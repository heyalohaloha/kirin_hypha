//! Candidate coherent-capture sideband guard. Only an observed pair can
//! withhold a scalar. No synthetic sideband, gain alteration or capture extension.
use rustfft::{num_complex::Complex64, FftPlanner};
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct SidebandWitness {
    pub fundamental_width_db: f64,
    pub weighted_thd_width_db: f64,
    pub low_carrier_ambiguous: bool,
}
pub fn coherent_sidebands(input: &[f64], fs: f64, carrier_bin: usize) -> Option<SidebandWitness> {
    let n = input.len();
    if n < 32
        || !fs.is_finite()
        || fs <= 0.
        || carrier_bin == 0
        || carrier_bin >= n / 2
        || input.iter().any(|v| !v.is_finite())
    {
        return None;
    }
    let df = fs / n as f64;
    let max_bin = (90. / df).floor() as usize;
    let min_bin = (0.5 / df).ceil().max(1.) as usize;
    let mut spectrum = input
        .iter()
        .map(|&v| Complex64::new(v, 0.))
        .collect::<Vec<_>>();
    FftPlanner::new().plan_fft_forward(n).process(&mut spectrum);
    let scale = n as f64;
    for s in &mut spectrum {
        *s /= scale;
    }
    let mut residual = spectrum.clone();
    residual[0] = Complex64::default();
    for k in (carrier_bin..n).step_by(carrier_bin) {
        if k <= n / 2 {
            residual[k] = Complex64::default();
            residual[n - k] = Complex64::default();
        }
    }
    let mut base_width = 0.;
    let mut thd = 0.;
    let mut power = 0.;
    let mut low_ambiguous = false;
    let last = ((20000. / df) as usize).min(n / 2 - 1) / carrier_bin;
    for order in 1..=last {
        let center = order * carrier_bin;
        let c = spectrum[center];
        let p = c.norm_sqr();
        let mut floor = (center.saturating_sub(max_bin * 2).max(1)
            ..=(center + max_bin * 2).min(n / 2 - 1))
            .filter(|k| k % carrier_bin != 0)
            .map(|k| residual[k].norm_sqr())
            .collect::<Vec<_>>();
        if floor.is_empty() {
            continue;
        }
        floor.sort_by(f64::total_cmp);
        let sigma = (floor[floor.len() / 2] / (2. * 2_f64.ln()))
            .sqrt()
            .max(c.norm() * super::distortion::CAPTURE_RATIO);
        if c.norm() <= 5. * sigma {
            continue;
        }
        if order == 1 && (carrier_bin as f64 * df) < 90. + 2. * df {
            // A lone resolved sideband is ambiguous at low carrier.
            // Near DC, the upper line may be one bin away from 2*f0 and
            // still distinguishable from its exact coherent harmonic.
            let mut others = false;
            for b in min_bin..=max_bin {
                if b % carrier_bin == 0 || center + b >= n / 2 {
                    continue;
                }
                let upper = center + b;
                let lower = center.abs_diff(b);
                let near_dc = lower < 2;
                for k in [upper, lower] {
                    if k == 0 || k >= n / 2 || residual[k].norm() <= 5. * sigma {
                        continue;
                    }
                    let harmonic_distance = (k % carrier_bin).min(carrier_bin - k % carrier_bin);
                    if harmonic_distance < 2 && !(near_dc && k == upper && harmonic_distance > 0) {
                        continue;
                    }
                    let hz = k as f64 * df;
                    let hum = [50., 60.]
                        .into_iter()
                        .any(|f| (hz - f * (hz / f).round()).abs() <= 0.5 * df);
                    if !hum {
                        others = true;
                    }
                }
            }
            low_ambiguous = others;
        }
        let mut pairs = Vec::new();
        for b in min_bin..=max_bin {
            if b % carrier_bin == 0 || center.abs_diff(b) < 2 || center + b >= n / 2 {
                continue;
            }
            let upper = residual[center + b];
            let lower = if center >= b {
                residual[center - b]
            } else {
                residual[n - (b - center)]
            };
            if upper.norm() > 5. * sigma && lower.norm() > 5. * sigma {
                pairs.push((b, upper, lower));
            }
        }
        if pairs.is_empty() {
            if order > 1 {
                power += p;
            }
            continue;
        }
        let mut lo = f64::INFINITY;
        let mut hi = 0_f64;
        // At most 90Hz envelope, independent of DSP callback. Uniform finite
        // capture reconstruction, not an assertion of a modulation frequency.
        let grid = (8 * max_bin).max(2048);
        for k in 0..grid {
            let angle = std::f64::consts::TAU * k as f64 / grid as f64;
            let mut z = c;
            for &(b, u, l) in &pairs {
                let q = Complex64::from_polar(1., b as f64 * angle);
                z += u * q + l * q.conj();
            }
            let a = z.norm();
            lo = lo.min(a);
            hi = hi.max(a);
        }
        let width = 20. * (hi / lo.max(1e-30)).log10();
        if order == 1 {
            base_width = width;
        } else {
            thd += p * width;
            power += p;
        }
    }
    let weighted = if power > 0. { thd / power } else { 0. };
    Some(SidebandWitness {
        fundamental_width_db: base_width,
        weighted_thd_width_db: weighted,
        low_carrier_ambiguous: low_ambiguous
            || ((carrier_bin as f64 * df) < 90. + 2. * df && base_width > 0.1),
    })
}
#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn coherent_stationary_and_high_pm() {
        for fs in [44100., 48000., 88200., 96000., 176400., 192000.] {
            let n = fs as usize;
            let k = 1000;
            let generate = |am: bool, pm: bool| {
                (0..n)
                    .map(|i| {
                        let t = i as f64 / fs;
                        let m = (std::f64::consts::TAU * 20. * t).sin();
                        0.1 * (if am { 1. + 0.05 * m } else { 1. })
                            * (std::f64::consts::TAU * k as f64 * t + if pm { 0.3 * m } else { 0. })
                                .sin()
                    })
                    .collect::<Vec<_>>()
            };
            for (a, p, expect) in [
                (false, false, false),
                (true, false, true),
                (false, true, false),
            ] {
                let q = coherent_sidebands(&generate(a, p), fs, k).unwrap();
                assert_eq!(q.fundamental_width_db > 0.1, expect);
            }
        }
    }
}
