//! Non-RT evidence of energy beyond the actually observed sweep tail. Shared
//! by mono, dense and one-axis stereo. No additional stimulus or audio samples.
use rustfft::{num_complex::Complex64, FftPlanner};
const M_FIRST: i32 = -12;
const M_LAST: i32 = 10;
/// The added frequencies reach 82.9 kHz; the half-octave groups go that far for
/// them only. The judgement is the same.
const M_LAST_HIGH: i32 = 13;
const LINE: f64 = 0.003;
fn center(f: f64, last: i32) -> Option<i32> {
    if !f.is_finite() || f <= 0. {
        return None;
    }
    let m = (2. * (f / 1000.).log2()).round() as i32;
    (M_FIRST..=last).contains(&m).then_some(m)
}
fn adjusted_center(f: f64, fs: f64, last: i32) -> Option<f64> {
    let c = 1000. * 2_f64.powf(f64::from(center(f, last)?) / 2.);
    let c = if 2. * c > 0.45 * fs { f } else { c };
    (c > 10. && c < 0.45 * fs).then_some(c)
}
fn start(f: f64, fs: f64, n: usize, end: usize) -> Option<usize> {
    if !f.is_finite() || f < 10. || f >= 0.45 * fs {
        return None;
    }
    let l = (0.045 * fs).ln();
    let cross = (n - 1) as f64 * (f / 10.).ln() / l;
    let remaining = n as f64 - cross - 3. * fs / f - 3. * (n as f64 * fs / (f * l)).sqrt();
    (remaining > 0.).then_some((remaining.floor() as usize).min(end - 1))
}
/// H is the *untapered* complex ratio; mask identifies source-supported bins.
/// Full symmetric FFT arrays. `None` is unobserved, not a witnessed zero.
pub(crate) fn flags(h: &[Complex64], mask: &[bool], fs: f64, freqs: &[f64]) -> Vec<Option<bool>> {
    flags_to(h, mask, fs, freqs, M_LAST)
}
pub(crate) fn flags_high(
    h: &[Complex64],
    mask: &[bool],
    fs: f64,
    freqs: &[f64],
) -> Vec<Option<bool>> {
    flags_to(h, mask, fs, freqs, M_LAST_HIGH)
}
fn flags_to(
    h: &[Complex64],
    mask: &[bool],
    fs: f64,
    freqs: &[f64],
    last: i32,
) -> Vec<Option<bool>> {
    let n = h.len();
    let mut out = vec![None; freqs.len()];
    if n < 4 || !n.is_multiple_of(2) || mask.len() != n || !fs.is_finite() || fs < 8000. {
        return out;
    }
    let end = (0.7 * n as f64).floor() as usize;
    let mut p = FftPlanner::<f64>::new();
    let inv = p.plan_fft_inverse(n);
    let mut buf = vec![Complex64::default(); n];
    let mut acc = vec![0.; end];
    let mut unit = vec![Complex64::default(); n];
    let mut unit_acc = vec![0.; end];
    let mut groups = std::collections::BTreeMap::<u64, Vec<usize>>::new();
    for (i, &f) in freqs.iter().enumerate() {
        if start(f, fs, n, end).is_some() {
            if let Some(c) = adjusted_center(f, fs, last) {
                groups.entry(c.to_bits()).or_default().push(i);
            }
        }
    }
    for (key, points) in groups {
        let c = f64::from_bits(key);
        let lo = (c / 2.).max(10.);
        let hi = (2. * c).min(0.45 * fs);
        if lo >= c || hi <= c {
            continue;
        }
        let mut u2 = 0.;
        buf.fill(Complex64::default());
        unit.fill(Complex64::default());
        for k in 1..n / 2 {
            let f = k as f64 * fs / n as f64;
            if !mask[k] || !mask[n - k] || f <= lo || f >= hi {
                continue;
            }
            let t = if f <= c {
                (c / f).ln() / (c / lo).ln()
            } else {
                (f / c).ln() / (hi / c).ln()
            };
            let b = (std::f64::consts::FRAC_PI_2 * t).cos().powi(2);
            let z = h[k] * b;
            if !z.re.is_finite() || !z.im.is_finite() {
                continue;
            }
            buf[k] = z;
            buf[n - k] = z.conj();
            unit[k] = Complex64::new(b, 0.);
            unit[n - k] = unit[k];
            u2 += 2. * b * b;
        }
        if u2 <= 0. {
            continue;
        }
        inv.process(&mut buf);
        // B alone witnesses the finite filter's own tail; never subtract it.
        inv.process(&mut unit);
        let u = (u2 * n as f64).sqrt();
        let mut unit_energy = 0.;
        for j in (0..end).rev() {
            unit_energy += unit[j].norm_sqr();
            unit_acc[j] = unit_energy;
        }
        let mut e = 0.;
        for j in (0..end).rev() {
            e += buf[j].norm_sqr();
            acc[j] = e;
        }
        for i in points {
            let f = freqs[i];
            let Some(j) = start(f, fs, n, end) else {
                continue;
            };
            let kf = f * n as f64 / fs;
            let nearest = kf.round();
            let k = kf.floor() as usize;
            let v = if (kf - nearest).abs() < 1.0e-8 {
                let k = nearest as usize;
                if k == 0 || k >= n / 2 || !mask[k] {
                    continue;
                }
                h[k].norm()
            } else {
                if k == 0 || k + 1 >= n / 2 || !mask[k] || !mask[k + 1] {
                    continue;
                }
                (h[k] * (1. - kf.fract()) + h[k + 1] * kf.fract()).norm()
            };
            if v <= 0. || !v.is_finite() {
                continue;
            }
            let r = acc[j].sqrt() / u / v;
            let r1 = unit_acc[j].sqrt() / u;
            if r.is_finite() && r1.is_finite() && r1 <= 0.004 {
                out[i] = Some(r > LINE.max(1.2 * r1));
            }
        }
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn no_center_or_no_tail_is_not_a_valid_zero() {
        assert!(center(20., M_LAST).is_some());
        assert!(center(25., M_LAST).is_some());
        assert!(center(8., M_LAST).is_none());
        assert!(center(82_900., M_LAST).is_none());
        assert!(center(82_900., M_LAST_HIGH).is_some());
        assert!(start(21599., 48000., 131072, 91750).is_none());
    }
    #[test]
    fn clipped_cosine_edge_does_not_fake_delayed_energy() {
        for fs in [44100., 48000., 88200., 96000., 176400., 192000.] {
            let n = 131072;
            let mut h = vec![Complex64::default(); n];
            let mut mask = vec![false; n];
            for k in 1..n / 2 {
                let f = k as f64 * fs / n as f64;
                if f >= 10. && f < 0.45 * fs {
                    h[k] = Complex64::new(1., 0.);
                    h[n - k] = h[k];
                    mask[k] = true;
                    mask[n - k] = true;
                }
            }
            let end = (0.7 * n as f64) as usize;
            let freqs = [20., 25., 16000., 18000., 20000.];
            let v = flags(&h, &mask, fs, &freqs);
            for (f, flag) in freqs.into_iter().zip(v) {
                if start(f, fs, n, end).is_some() {
                    assert!(flag == Some(false) || flag.is_none(), "{fs} {f}");
                } else {
                    assert_eq!(flag, None);
                }
            }
        }
    }
    #[test]
    fn delayed_second_path_is_not_hidden_by_dominant_zero_arrival() {
        for fs in [44100., 48000., 88200., 96000., 176400., 192000.] {
            let n = 131072;
            let mut h = vec![Complex64::default(); n];
            let mut mask = vec![false; n];
            for k in 1..n / 2 {
                let hz = k as f64 * fs / n as f64;
                if hz < 10. || hz >= 0.45 * fs {
                    continue;
                }
                let v = Complex64::new(1., 0.)
                    + Complex64::from_polar(
                        0.2,
                        -std::f64::consts::TAU * k as f64 * 32768. / n as f64,
                    );
                h[k] = v;
                h[n - k] = v.conj();
                mask[k] = true;
                mask[n - k] = true;
            }
            let freq = 16000.;
            let good = 1000.;
            let flags = flags(&h, &mask, fs, &[good, freq]);
            assert_eq!(flags[0], Some(false));
            assert_eq!(flags[1], Some(true));
        }
    }
    #[test]
    fn delayed_second_path_is_seen_at_the_added_frequencies_too() {
        for (fs, hz) in [
            (96_000., 41_400.),
            (176_400., 40_000.),
            (176_400., 76_000.),
            (192_000., 82_900.),
        ] {
            let n = 131072;
            let mut h = vec![Complex64::default(); n];
            let mut plain = h.clone();
            let mut mask = vec![false; n];
            for k in 1..n / 2 {
                let f = k as f64 * fs / n as f64;
                if f < 10. || f >= 0.45 * fs {
                    continue;
                }
                let one = Complex64::new(1., 0.);
                let v = one
                    + Complex64::from_polar(
                        0.2,
                        -std::f64::consts::TAU * k as f64 * 32768. / n as f64,
                    );
                (h[k], h[n - k]) = (v, v.conj());
                (plain[k], plain[n - k]) = (one, one);
                (mask[k], mask[n - k]) = (true, true);
            }
            assert_ne!(
                flags_high(&h, &mask, fs, &[hz])[0],
                Some(false),
                "{fs} {hz}"
            );
            assert_ne!(
                flags_high(&plain, &mask, fs, &[hz])[0],
                Some(true),
                "{fs} {hz}"
            );
        }
    }
}
