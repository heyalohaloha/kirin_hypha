//! Non-RT calculations for already validated input windows.
//! No host capture, band filters, or inference about perception.

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct LowBandPreRinging {
    /// Energy strictly before the independently located main arrival minus guard,
    /// divided by the energy of the entire observed impulse window.
    pub leading_energy_fraction: f64,
    /// How far before main arrival the first excursion above the supplied
    /// detection floor appears. No above-floor excursion is not a zero duration.
    pub observed_lead_ms: Option<f64>,
}

/// Non-RT only. Accepts an already validated band-limited response on the
/// same time base as the independent main-arrival index. The caller must
/// exclude ambiguous arrivals, low-coherence bins and truncated response
/// windows. Never infer alignment, the floor, or a latency correction here.
pub fn pre_ringing(
    impulse: &[f32],
    main_arrival: usize,
    guard_frames: usize,
    sample_rate_hz: u32,
    detection_floor: f32,
) -> Option<LowBandPreRinging> {
    let leading_end = main_arrival.checked_sub(guard_frames)?;
    if leading_end == 0
        || main_arrival >= impulse.len().checked_sub(1)?
        || !(8_000..=384_000).contains(&sample_rate_hz)
        || !detection_floor.is_finite()
        || detection_floor <= 0.0
    {
        return None;
    }

    let (mut leading_energy, mut total_energy) = (0.0_f64, 0.0_f64);
    let (mut first_excursion, mut main_above_floor) = (None, false);
    for (frame, &value) in impulse.iter().enumerate() {
        if !value.is_finite() {
            return None;
        }
        let power = f64::from(value).powi(2);
        total_energy += power;
        if frame < leading_end {
            leading_energy += power;
            if first_excursion.is_none() && value.abs() > detection_floor {
                first_excursion = Some(frame);
            }
        } else if frame >= main_arrival && value.abs() > detection_floor {
            main_above_floor = true;
        }
    }
    if !main_above_floor {
        return None;
    }

    Some(LowBandPreRinging {
        leading_energy_fraction: leading_energy / total_energy,
        observed_lead_ms: first_excursion
            .map(|frame| (main_arrival - frame) as f64 * 1_000.0 / f64::from(sample_rate_hz)),
    })
}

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
        positive_to_negative_peak_db: (hi > 0.0 && lo < 0.0).then(|| 20.0 * (hi / -lo).log10()),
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
