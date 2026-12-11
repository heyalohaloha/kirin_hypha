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
    /// Distortion power of exactly those requested orders.
    pub thd: DistortionDbc,
    /// Broadband residual power, excluding DC and the carrier.
    pub thd_plus_noise: DistortionDbc,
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
    let mut thd_upper = 0.0;
    let mut unresolved = false;
    let harmonics = (2..=usize::from(highest_order))
        .map(|order| {
            let p = power(order * f);
            if p <= bin_floor {
                unresolved = true;
                thd_upper += bin_floor;
                DistortionDbc::AtMost(dbc(bin_floor))
            } else {
                thd_upper += p;
                DistortionDbc::Observed(dbc(p))
            }
        })
        .collect();
    let residual: f64 = (1..=n / 2).filter(|&bin| bin != f).map(power).sum();
    Some(HarmonicReadback {
        fundamental_dbfs: 10.0 * fundamental.log10(),
        harmonics,
        thd: if unresolved {
            DistortionDbc::AtMost(dbc(thd_upper))
        } else {
            DistortionDbc::Observed(dbc(thd_upper))
        },
        thd_plus_noise: if residual <= residual_floor {
            DistortionDbc::AtMost(dbc(residual_floor))
        } else {
            DistortionDbc::Observed(dbc(residual))
        },
    })
}
