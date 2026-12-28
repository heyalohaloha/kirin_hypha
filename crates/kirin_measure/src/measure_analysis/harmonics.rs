//! Non-RT THD and THD+N on one proven whole-cycle, steady captured channel.
//! Audio, calibration, alias exclusion, and the measurement floors are owned
//! by the caller; a sample window is not a license to infer those facts.
use rustfft::{num_complex::Complex64, FftPlanner};

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum DistortionDbc {
    Observed(f64),
    /// The component was not resolved at the supplied independent floor.
    AtMost(f64),
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct HarmonicFloor {
    /// Absolute RMS for one spectral bin, in the same units as the PCM.
    pub bin_rms: f64,
    /// Absolute RMS for the full residual, not a per-bin noise estimate.
    pub residual_rms: f64,
}

#[derive(Debug, PartialEq)]
pub struct HarmonicReadback {
    /// RMS relative to unit full-scale amplitude, not sample peak.
    pub fundamental_dbfs: f64,
    /// Consecutive orders starting at two, in request order.
    pub harmonics: Vec<DistortionDbc>,
    /// All harmonic orders through 20 kHz, strictly below Nyquist.
    /// Missing when no higher harmonic fits within that band.
    pub thd: Option<DistortionDbc>,
    pub thd_upper_frequency_hz: f64,
    /// 20 Hz–20 kHz residual divided by total RMS in the same band.
    /// Missing when the capture cannot establish that entire band.
    pub thd_plus_noise: Option<DistortionDbc>,
}

pub fn coherent_harmonics(
    observed: &[f32],
    sample_rate_hz: u32,
    fundamental_cycles: u32,
    highest_order: u16,
    floor: HarmonicFloor,
) -> Option<HarmonicReadback> {
    let n = observed.len();
    if !(8_000..=384_000).contains(&sample_rate_hz)
        || !(32..=1 << 18).contains(&n)
        || fundamental_cycles == 0
        || !(2..=64).contains(&highest_order)
        || observed.iter().any(|sample| !sample.is_finite())
        || floor.bin_rms <= 0.0
        || floor.residual_rms <= 0.0
    {
        return None;
    }
    let f = usize::try_from(fundamental_cycles).ok()?;
    let highest_bin = f.checked_mul(usize::from(highest_order))?;
    if highest_bin >= n.div_ceil(2) {
        return None; // No aliased or Nyquist harmonic is silently relabelled.
    }
    let bin_floor = floor.bin_rms.powi(2);
    let residual_floor = floor.residual_rms.powi(2);
    if !bin_floor.is_finite()
        || !residual_floor.is_finite()
        || bin_floor == 0.0
        || residual_floor == 0.0
    {
        return None;
    }
    let mut spectrum: Vec<_> = observed
        .iter()
        .map(|&sample| Complex64::new(f64::from(sample), 0.0))
        .collect();
    FftPlanner::new().plan_fft_forward(n).process(&mut spectrum);
    let power = |bin: usize| {
        let scale = if bin * 2 == n { 1.0 } else { 2.0 };
        scale * spectrum[bin].norm_sqr() / (n as f64).powi(2)
    };
    let fundamental = power(f);
    if fundamental <= bin_floor {
        return None;
    }
    let dbc = |p: f64| 10.0 * (p.log10() - fundamental.log10());
    let read_bin = |p: f64| {
        if p <= bin_floor {
            DistortionDbc::AtMost(dbc(bin_floor))
        } else {
            DistortionDbc::Observed(dbc(p))
        }
    };
    let harmonics = (2..=usize::from(highest_order))
        .map(|order| read_bin(power(order * f)))
        .collect();

    let high_bin_20k = (20_000 * n as u64 / u64::from(sample_rate_hz)) as usize;
    let thd_end = high_bin_20k.min(n.div_ceil(2) - 1);
    let last_order = thd_end / f;
    let thd = if last_order >= 2 {
        let mut upper = 0.0;
        let mut unresolved = false;
        for order in 2..=last_order {
            let p = power(order * f);
            unresolved |= p <= bin_floor;
            upper += p.max(bin_floor);
        }
        Some(if unresolved {
            DistortionDbc::AtMost(dbc(upper))
        } else {
            DistortionDbc::Observed(dbc(upper))
        })
    } else {
        None
    };

    let low_bin_20hz = (20 * n as u64).div_ceil(u64::from(sample_rate_hz)) as usize;
    let thd_plus_noise = (sample_rate_hz >= 40_000 && (low_bin_20hz..=high_bin_20k).contains(&f))
        .then(|| {
            let residual: f64 = (low_bin_20hz..=high_bin_20k)
                .filter(|&bin| bin != f)
                .map(power)
                .sum();
            let total = fundamental + residual;
            let relative_db = |p: f64| 10.0 * (p.min(total).log10() - total.log10());
            if residual <= residual_floor {
                DistortionDbc::AtMost(relative_db(residual_floor))
            } else {
                DistortionDbc::Observed(relative_db(residual))
            }
        });
    Some(HarmonicReadback {
        fundamental_dbfs: 10.0 * fundamental.log10(),
        harmonics,
        thd,
        thd_upper_frequency_hz: 20_000.0_f64.min(f64::from(sample_rate_hz) / 2.0),
        thd_plus_noise,
    })
}

/// One step of a 24-bit sample. A return that is exactly zero is quieter than
/// this; the value stands for "at most", never for measured noise.
pub const ZERO_RETURN_RMS: f64 = 1.0 / 16_777_216.0;

// Separate one-second POST trace from a silent PRE. Ignore the first 0.5 s
// after the timing marker. Require both remaining quarters to agree; an
// impulse tail cannot stand in for measured noise. A return that is digital
// zero throughout is a confirmed zero, not a failed observation.
pub fn silent_rms(pre: &[f32], post: &[f32], rate: u32) -> Option<HarmonicFloor> {
    if rate <= 40_000
        || !rate.is_multiple_of(4)
        || pre.len() != rate as usize
        || post.len() != pre.len()
        || pre.iter().any(|&v| v != 0.)
        || post.iter().any(|v| !v.is_finite())
    {
        return None;
    }
    let n = pre.len() / 4;
    if post[2 * n..].iter().all(|&v| v == 0.) {
        return Some(HarmonicFloor {
            bin_rms: ZERO_RETURN_RMS,
            residual_rms: ZERO_RETURN_RMS,
        });
    }
    let fft = FftPlanner::<f64>::new().plan_fft_forward(n);
    let observed = |window: &[f32]| -> Option<(f64, f64)> {
        let mut x = window
            .iter()
            .map(|&v| Complex64::new(v.into(), 0.))
            .collect::<Vec<_>>();
        fft.process(&mut x);
        let (mut sum, mut largest) = (0., 0_f64);
        for value in x.get(5..=5000)? {
            let power = 2. * value.norm_sqr() / (n as f64).powi(2);
            sum += power;
            largest = largest.max(power);
        }
        (sum.is_finite() && sum > 0.).then_some((sum, largest))
    };
    let (a, x) = observed(&post[2 * n..3 * n])?;
    let (b, y) = observed(&post[3 * n..])?;
    if (10. * (a / b).log10()).abs() > 1. {
        return None;
    }
    Some(HarmonicFloor {
        bin_rms: x.max(y).sqrt(),
        residual_rms: a.max(b).sqrt(),
    })
}

#[cfg(test)]
mod silent_tests {
    use super::*;
    #[test]
    fn a_digital_zero_return_is_a_confirmed_zero() {
        let pre = vec![0.0f32; 48_000];
        let floor = silent_rms(&pre, &pre, 48_000).unwrap();
        assert_eq!(floor.residual_rms, ZERO_RETURN_RMS);
        // Something returned and then stopped is still not a noise reading.
        let mut tail = pre.clone();
        tail[30_000] = 0.5;
        assert!(silent_rms(&pre, &tail, 48_000).is_none());
    }
    #[test]
    fn thd_plus_noise_is_read_over_a_confirmed_zero() {
        let pre = vec![0.0f32; 48_000];
        let floor = silent_rms(&pre, &pre, 48_000).unwrap();
        let n = 65_536;
        let k = 1365;
        let tone: Vec<f32> = (0..n)
            .map(|i| {
                let turn = |h: usize| std::f64::consts::TAU * (h * k * i % n) as f64 / n as f64;
                (0.125 * turn(1).sin() + 0.00125 * turn(2).sin()) as f32
            })
            .collect();
        let got = coherent_harmonics(&tone, 48_000, k as u32, 10, floor).unwrap();
        let DistortionDbc::Observed(db) = got.thd_plus_noise.unwrap() else {
            panic!("{got:?}");
        };
        // 10 log10(0.01^2 / (1 + 0.01^2))
        assert!((db + 40.000_434).abs() < 1e-3, "{db}");
    }
}
