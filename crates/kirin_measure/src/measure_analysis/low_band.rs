//! Non-RT calculations for already validated input windows.
//! No host capture, band filters, or inference about perception.

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum MonoFold {
    Decibels(f64),
    CompleteCancellation,
    Missing,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct LowBandStereo {
    pub centered_correlation: Option<f64>,
    pub side_power_fraction: Option<f64>,
    pub mono_fold: MonoFold,
}

/// Two equal-length, concurrent, band-limited channels; no missing-channel fallback.
/// Fully silent windows return a valid observation with no numeric measurements.
pub fn stereo_in_band(left: &[f32], right: &[f32]) -> Option<LowBandStereo> {
    if left.len() < 2 || left.len() != right.len() {
        return None;
    }
    let (mut lm, mut rm, mut ll, mut rr, mut lr, mut mid, mut side) =
        (0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0);
    for (i, (&l, &r)) in left.iter().zip(right).enumerate() {
        if !l.is_finite() || !r.is_finite() {
            return None;
        }
        let (l, r) = (f64::from(l), f64::from(r));
        let n = (i + 1) as f64;
        let ld = l - lm;
        let rd = r - rm;
        lm += ld / n;
        rm += rd / n;
        ll += ld * (l - lm);
        rr += rd * (r - rm);
        lr += ld * (r - rm);
        mid += ((l + r) * 0.5).powi(2);
        side += ((l - r) * 0.5).powi(2);
    }
    let power = mid + side;
    Some(LowBandStereo {
        centered_correlation: (ll > 0.0 && rr > 0.0)
            .then(|| (lr / (ll * rr).sqrt()).clamp(-1.0, 1.0)),
        side_power_fraction: (power > 0.0).then(|| side / power),
        mono_fold: if power == 0.0 {
            MonoFold::Missing
        } else if mid == 0.0 {
            MonoFold::CompleteCancellation
        } else {
            MonoFold::Decibels(10.0 * (mid / power).log10())
        },
    })
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct LowBandBias {
    pub mean_dc: f64,
    pub positive_to_negative_peak_db: Option<f64>,
}

/// Do not use this with a DC-blocked signal or an incomplete settling window.
pub fn waveform_bias(unfiltered_steady: &[f32]) -> Option<LowBandBias> {
    if unfiltered_steady.len() < 2 {
        return None;
    }
    let (mut sum, mut hi, mut lo) = (0.0_f64, 0.0_f64, 0.0_f64);
    for &s in unfiltered_steady {
        if !s.is_finite() {
            return None;
        }
        let s = f64::from(s);
        sum += s;
        hi = hi.max(s);
        lo = lo.min(s);
    }
    Some(LowBandBias {
        mean_dc: sum / unfiltered_steady.len() as f64,
        positive_to_negative_peak_db: (hi > 0.0 && lo < 0.0)
            .then(|| 20.0 * (hi / -lo).log10()),
    })
}

/// The caller supplies only observed high-band envelope values from an
/// eligible low+high stimulus window. No interpolation below the stated floor.
pub fn physical_modulation_depth_db(envelope: &[f32], floor: f32) -> Option<f64> {
    if envelope.len() < 2 || !floor.is_finite() || floor <= 0.0 {
        return None;
    }
    let (mut min, mut max) = (f32::INFINITY, 0.0_f32);
    for &value in envelope {
        if !value.is_finite() || value < floor {
            return None;
        }
        min = min.min(value);
        max = max.max(value);
    }
    Some(20.0 * (f64::from(max) / f64::from(min)).log10())
}
