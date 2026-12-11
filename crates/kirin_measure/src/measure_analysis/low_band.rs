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
/// windows. The nominated arrival sample must exceed the supplied floor; a
/// later echo cannot substitute for the main arrival. Never infer alignment,
/// the floor, or a latency correction here.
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
        || impulse[main_arrival].abs() <= detection_floor
    {
        return None;
    }

    let (mut leading_energy, mut total_energy) = (0.0_f64, 0.0_f64);
    let mut first_excursion = None;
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
        }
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
/// A silent channel cannot establish a two-channel observation. Preserve it
/// as missing rather than treating silence as a measured mono loss.
pub fn stereo_in_band(left: &[f32], right: &[f32]) -> Option<LowBandStereo> {
    if left.len() < 2 || left.len() != right.len() {
        return None;
    }
    let (mut lm, mut rm, mut ll, mut rr, mut lr, mut mid, mut side) =
        (0.0, 0.0, 0.0, 0.0, 0.0, 0.0, 0.0);
    let (mut left_signal, mut right_signal) = (false, false);
    for (i, (&l, &r)) in left.iter().zip(right).enumerate() {
        if !l.is_finite() || !r.is_finite() {
            return None;
        }
        left_signal |= l != 0.0;
        right_signal |= r != 0.0;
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
    if !left_signal || !right_signal {
        return Some(LowBandStereo {
            centered_correlation: None,
            side_power_fraction: None,
            mono_fold: MonoFold::Missing,
        });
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

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct LowBandGainTransition {
    /// Bounds from the observed pairs of points that bracket 10% and 90%.
    /// Lower bound zero means unresolved at this observation resolution.
    pub lower_ms: f64,
    pub upper_ms: f64,
}

/// A gain envelope from one eligible carrier-frequency step. The caller
/// independently establishes both steady gain plateaus and uses envelope
/// windows long enough to span the carrier period. Do not infer anything
/// from audio peaks, unavailable trigger material or a non-stationary run.
pub fn gain_transition_bounds(
    envelope: &[f32],
    initial_gain: f32,
    final_gain: f32,
    frames_per_observation: u32,
    sample_rate_hz: u32,
) -> Option<LowBandGainTransition> {
    if !(8_000..=384_000).contains(&sample_rate_hz)
        || frames_per_observation == 0
        || envelope.len() < 2
        || !initial_gain.is_finite()
        || !final_gain.is_finite()
        || initial_gain < 0.0
        || final_gain < 0.0
        || initial_gain == final_gain
    {
        return None;
    }
    let baseline = f64::from(initial_gain);
    let change = f64::from(final_gain) - baseline;
    let mut first_mid = None;
    let mut first_late = None;
    for (i, &gain) in envelope.iter().enumerate() {
        if !gain.is_finite() || gain < 0.0 {
            return None;
        }
        let progress = (f64::from(gain) - baseline) / change;
        if i == 0 && progress >= 0.1 {
            return None;
        }
        if first_mid.is_none() && progress >= 0.1 {
            first_mid = Some(i);
        } else if first_mid.is_some() && progress < 0.1 {
            // A recrossing makes this onset or recovery ambiguous.
            return None;
        }
        if first_late.is_none() && progress >= 0.9 {
            first_late = Some(i);
        } else if first_late.is_some() && progress < 0.9 {
            return None;
        }
    }

    let discrete_gap = first_late?.checked_sub(first_mid?)?;
    let step_ms = 1_000.0 * f64::from(frames_per_observation) / f64::from(sample_rate_hz);
    Some(LowBandGainTransition {
        lower_ms: discrete_gap.saturating_sub(1) as f64 * step_ms,
        upper_ms: (discrete_gap as f64 + 1.0) * step_ms,
    })
}

/// One low-tone harmonic. No below-floor or out-of-band value is fabricated.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct CoherentHarmonic {
    pub order: u16,
    pub hz: f64,
    pub level_dbc: Option<f64>,
}

/// Non-RT low-frequency harmonic analysis of one stationary, integer-cycle tone.
/// The caller verifies timing, overload, alias isolation, and that no unrelated
/// tone occupies a requested harmonic bin. This is not a sweep deconvolver or
/// a classifier of nonlinear systems. Call separately for each input level and
/// each channel, never with a stereo sum.
pub fn coherent_low_harmonics(
    window: &[f32],
    sample_rate_hz: u32,
    fundamental_cycles: u32,
    detection_floor: f64,
) -> Option<Vec<CoherentHarmonic>> {
    let n = window.len();
    if !(32..=1 << 18).contains(&n)
        || !(8_000..=384_000).contains(&sample_rate_hz)
        || fundamental_cycles == 0
        || !detection_floor.is_finite()
        || detection_floor <= 0.0
        || window.iter().any(|value| !value.is_finite())
    {
        return None;
    }
    let fundamental_bin = usize::try_from(fundamental_cycles).ok()?;
    if fundamental_bin > n / 2 {
        return None;
    }
    let fundamental_hz = f64::from(sample_rate_hz) * fundamental_bin as f64 / n as f64;
    if !(40.0..=160.0).contains(&fundamental_hz) {
        return None;
    }
    // Integer-cycle observations already land on exact bins. Use one
    // rectangular transform for every harmonic, without taper or zero padding.
    use rustfft::{num_complex::Complex64, FftPlanner};
    let mut spectrum: Vec<_> = window
        .iter()
        .map(|&sample| Complex64::new(f64::from(sample), 0.0))
        .collect();
    FftPlanner::new().plan_fft_forward(n).process(&mut spectrum);
    let amplitude = |bin: usize| 2.0 * spectrum[bin].norm() / n as f64;
    let fundamental = amplitude(fundamental_bin);
    if fundamental < detection_floor {
        return None;
    }
    let mut harmonics = Vec::new();
    for order in 2..=50u16 {
        let bin = usize::from(order) * fundamental_bin;
        let hz = fundamental_hz * f64::from(order);
        if hz > 2_000.0 || 2 * bin >= n {
            break;
        }
        if hz < 100.0 {
            continue;
        }
        let measured = amplitude(bin);
        harmonics.push(CoherentHarmonic {
            order,
            hz,
            level_dbc: (measured >= detection_floor)
                .then(|| 20.0 * (measured / fundamental).log10()),
        });
    }
    Some(harmonics)
}
