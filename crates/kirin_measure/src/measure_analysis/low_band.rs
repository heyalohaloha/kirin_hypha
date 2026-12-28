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
/// A silent or DC-only channel cannot establish a two-channel observation.
/// Center each channel before the fold, matching the stated band excluding
/// DC. Opposite offsets alone are not observed mono cancellation.
pub fn stereo_in_band(left: &[f32], right: &[f32]) -> Option<LowBandStereo> {
    if left.len() < 2 || left.len() != right.len() {
        return None;
    }
    let (mut lm, mut rm, mut ll, mut rr, mut lr) = (0.0, 0.0, 0.0, 0.0, 0.0);
    let (mut mm, mut sm, mut mid, mut side) = (0.0, 0.0, 0.0, 0.0);
    for (i, (&l, &r)) in left.iter().zip(right).enumerate() {
        if !l.is_finite() || !r.is_finite() {
            return None;
        }
        let (l, r) = (f64::from(l), f64::from(r));
        let n = (i + 1) as f64;
        let (ld, rd) = (l - lm, r - rm);
        lm += ld / n;
        rm += rd / n;
        ll += ld * (l - lm);
        rr += rd * (r - rm);
        lr += ld * (r - rm);
        let (m, s) = ((l + r) * 0.5, (l - r) * 0.5);
        let (md, sd) = (m - mm, s - sm);
        mm += md / n;
        sm += sd / n;
        mid += md * (m - mm);
        side += sd * (s - sm);
    }
    if ll <= 0.0 || rr <= 0.0 {
        return Some(LowBandStereo {
            centered_correlation: None,
            side_power_fraction: None,
            mono_fold: MonoFold::Missing,
        });
    }
    let power = mid + side;
    Some(LowBandStereo {
        centered_correlation: Some((lr / (ll * rr).sqrt()).clamp(-1.0, 1.0)),
        side_power_fraction: (power > 0.0).then_some(side / power),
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
    // The coherent bin is exactly (bin * rate) / frames. Check the
    // inclusive band against that rational, not a rounded Hz value.
    let hz_numerator = |bin: usize| bin as u64 * u64::from(sample_rate_hz);
    let frames = n as u64;
    if !(40 * frames..=160 * frames).contains(&hz_numerator(fundamental_bin)) {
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
        let numerator = hz_numerator(bin);
        if numerator > 2_000 * frames || 2 * bin >= n {
            break;
        }
        if numerator < 100 * frames {
            continue;
        }
        let hz = numerator as f64 / frames as f64;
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

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum ModulationControl {
    HighOnly,
    LowOnly,
    Both,
}

/// Amplitudes from the same narrow high-band extractor. Trial IDs identify
/// independent recorded controls; stimulus grid is the already witnessed cue,
/// not a wall-clock timestamp or the UI's selected plotting range.
pub struct HighBandEnvelope<'a> {
    pub control: ModulationControl,
    pub trial_id: std::num::NonZeroU64,
    pub stimulus_grid: std::num::NonZeroU64,
    pub relative_first_frame: i64,
    pub sample_rate_hz: u32,
    pub hop_frames: u32,
    pub amplitudes: &'a [f32],
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct ControlledModulation {
    pub observed_depth_db: f64,
    pub high_only_depth_db: f64,
    pub observed_low_cycles: f64,
    /// Only the component fitted at the planned low-tone frequency; not the
    /// broadband extrema above, a loudness estimate, or proof of causation.
    pub at_low_tone: Option<ToneModulationFit>,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct ToneModulationFit {
    pub depth_db: f64,
    /// Fraction of non-constant envelope energy explained by the fitted tone.
    pub explained_fraction: f64,
}

fn fit_envelope_at_tone(
    envelope: &[f32],
    cycles_per_point: f64,
    floor: f32,
) -> Option<ToneModulationFit> {
    // Least-squares with an intercept, so a non-integral number of observed
    // cycles does not reclassify the DC level as coherent modulation.
    let (mut mx, mut mc, mut ms) = (0.0, 0.0, 0.0);
    let (mut xx, mut cc, mut ss, mut cs, mut xc, mut xs) = (0.0, 0.0, 0.0, 0.0, 0.0, 0.0);
    let mut phase = 0.0_f64;
    let phase_step = std::f64::consts::TAU * cycles_per_point;
    for (i, &sample) in envelope.iter().enumerate() {
        let x = f64::from(sample);
        let (s, c) = phase.sin_cos();
        phase = (phase + phase_step).rem_euclid(std::f64::consts::TAU);
        let n = (i + 1) as f64;
        let (dx, dc, ds) = (x - mx, c - mc, s - ms);
        mx += dx / n;
        mc += dc / n;
        ms += ds / n;
        xx += dx * (x - mx);
        cc += dc * (c - mc);
        ss += ds * (s - ms);
        cs += dc * (s - ms);
        xc += dx * (c - mc);
        xs += dx * (s - ms);
    }
    let determinant: f64 = cc * ss - cs * cs;
    if !determinant.is_finite() || determinant <= f64::EPSILON * cc * ss || xx <= 0.0 {
        return None;
    }
    let ac = (xc * ss - xs * cs) / determinant;
    let as_ = (xs * cc - xc * cs) / determinant;
    let amplitude = ac.hypot(as_);
    let intercept = mx - ac * mc - as_ * ms;
    let lo = intercept - amplitude;
    if lo < f64::from(floor) || !amplitude.is_finite() || amplitude == 0.0 {
        return None;
    }
    Some(ToneModulationFit {
        depth_db: 20.0 * ((intercept + amplitude) / lo).log10(),
        explained_fraction: ((ac * xc + as_ * xs) / xx).clamp(0.0, 1.0),
    })
}

/// Distinguishes invalid observation from a measured 0 dB modulation depth.
/// A strong direct harmonic in the low-only control does not prove pumping.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum ModulationRejection {
    InvalidObservation,
    LowCycleCoverage,
    HighOnlyUnstable,
    DirectHighBandEnergy,
    MixedBelowFloor,
}

/// Compare three independent trials of the same planned cue. The caller must
/// have separately qualified actual stimulus arrival, gains, carrier frequency
/// and extraction. A matched sample grid alone does not establish any of them.
pub fn controlled_high_band_modulation(
    high_only: &HighBandEnvelope<'_>,
    low_only: &HighBandEnvelope<'_>,
    both: &HighBandEnvelope<'_>,
    low_frequency_hz: f64,
    high_frequency_hz: f64,
    calibrated_floor: f32,
    control_depth_limit_db: f64,
) -> Result<ControlledModulation, ModulationRejection> {
    use self::ModulationRejection::*;
    let same_grid = |other: &HighBandEnvelope<'_>| {
        high_only.stimulus_grid == other.stimulus_grid
            && high_only.relative_first_frame == other.relative_first_frame
            && high_only.sample_rate_hz == other.sample_rate_hz
            && high_only.hop_frames == other.hop_frames
            && high_only.amplitudes.len() == other.amplitudes.len()
    };
    if high_only.control != ModulationControl::HighOnly
        || low_only.control != ModulationControl::LowOnly
        || both.control != ModulationControl::Both
        || high_only.trial_id == low_only.trial_id
        || high_only.trial_id == both.trial_id
        || low_only.trial_id == both.trial_id
        || !same_grid(low_only)
        || !same_grid(both)
        || !(8_000..=384_000).contains(&high_only.sample_rate_hz)
        || high_only.hop_frames == 0
        || !(30.0..=120.0).contains(&low_frequency_hz)
        || !(high_frequency_hz > 2.0 * low_frequency_hz
            && high_frequency_hz + low_frequency_hz < f64::from(high_only.sample_rate_hz) * 0.5)
        || !calibrated_floor.is_finite()
        || calibrated_floor <= 0.0
        || !control_depth_limit_db.is_finite()
        || control_depth_limit_db < 0.0
    {
        return Err(InvalidObservation);
    }
    let elapsed_frames = high_only
        .amplitudes
        .len()
        .checked_sub(1)
        .and_then(|points| i64::try_from(points).ok())
        .and_then(|points| points.checked_mul(i64::from(high_only.hop_frames)))
        .filter(|offset| {
            high_only
                .relative_first_frame
                .checked_add(*offset)
                .is_some()
        })
        .ok_or(InvalidObservation)?;
    let seconds_per_step = f64::from(high_only.hop_frames) / f64::from(high_only.sample_rate_hz);
    let observed_low_cycles =
        elapsed_frames as f64 * low_frequency_hz / f64::from(high_only.sample_rate_hz);
    if observed_low_cycles < 2.0 || seconds_per_step * low_frequency_hz > 0.25 {
        return Err(LowCycleCoverage);
    }
    if low_only
        .amplitudes
        .iter()
        .any(|v| !v.is_finite() || *v < 0.0)
    {
        return Err(InvalidObservation);
    }
    if low_only.amplitudes.iter().any(|v| *v >= calibrated_floor) {
        return Err(DirectHighBandEnergy);
    }
    let reference = physical_modulation_depth_db(high_only.amplitudes, calibrated_floor)
        .filter(|depth| *depth <= control_depth_limit_db)
        .ok_or(HighOnlyUnstable)?;
    let observed =
        physical_modulation_depth_db(both.amplitudes, calibrated_floor).ok_or(MixedBelowFloor)?;
    Ok(ControlledModulation {
        observed_depth_db: observed,
        high_only_depth_db: reference,
        observed_low_cycles,
        at_low_tone: fit_envelope_at_tone(
            both.amplitudes,
            seconds_per_step * low_frequency_hz,
            calibrated_floor,
        ),
    })
}
