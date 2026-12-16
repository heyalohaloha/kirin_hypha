//! U06 offline response and static gain candidates. No live/FFI binding or file output.
#[path = "measure_analysis/log_sweep.rs"]
pub mod log_sweep;
#[path = "measure_analysis/pink_response.rs"]
pub mod pink;

use crate::measure_probe_signal::{
    RESPONSE_FRAMES, RESPONSE_SWEEP_RATE_FRACTION, RESPONSE_SWEEP_START_HZ,
};
use crate::{
    measure_export::PlotPoint,
    measure_presentation::repeats::{
        prepare_repeat_point, subtraction_roundoff, RepeatObservation, RepeatPointScope, RepeatUnit,
    },
    measure_result_owner::MeasureTicket,
};
use rustfft::{num_complex::Complex, FftPlanner};
use sha2::{Digest, Sha256};
use std::{
    f64::consts::{PI, TAU},
    num::NonZeroU64,
};

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum PhaseBasis {
    Raw,
    Aligned { delay_samples: f64 },
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct ResponseBin {
    pub hz: f64,
    pub gain_db: Option<f64>,
    pub phase_radians: Option<f64>,
    pub group_delay_seconds: Option<f64>,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum ResponseError {
    Invalid,
    NoReference,
}

pub fn deconvolve_response(
    source: &[f32],
    capture: &[f32],
    rate: u32,
    basis: PhaseBasis,
) -> Result<Vec<ResponseBin>, ResponseError> {
    response_bins(source, capture, rate, basis, None)
}

/// A complete independently clocked quiet window. Missing is None,
/// never VerifiedZero and never a measured reference with amplitude 0.
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum QuietFloor {
    VerifiedZero,
    Measured(f64),
}

/// Independent noise references on the same normalized FFT amplitude basis
/// (FFT norm / frame count), not inferred from the signal being measured.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct SweepNoiseFloor {
    pub source: f64,
    pub capture: f64,
    upper: u8,
}

impl SweepNoiseFloor {
    /// Upper limit is only for admission, never a measured background.
    pub fn has_limit(self) -> bool {
        self.upper != 0
    }
    pub fn from_quiet(repeats: [[QuietFloor; 2]; 3]) -> Option<Self> {
        let mut upper = 0;
        let mut read = |lane: usize| match repeats.map(|r| r[lane]) {
            [QuietFloor::VerifiedZero, QuietFloor::VerifiedZero, QuietFloor::VerifiedZero] => {
                upper |= 1 << lane;
                // Same RMS/√N normalization as three ordinary observations.
                Some(2_f64.powi(-24) / f64::from(RESPONSE_FRAMES).sqrt())
            }
            [QuietFloor::Measured(a), QuietFloor::Measured(b), QuietFloor::Measured(c)]
                if [a, b, c].iter().all(|v| *v > 0. && v.is_finite()) =>
            {
                Some(a.max(b).max(c))
            }
            _ => None,
        };
        let value = Self {
            source: read(0)?,
            capture: read(1)?,
            upper,
        };
        value.is_usable().then_some(value)
    }

    /// A numeric guard only; the caller still needs independent measured floors.
    pub fn is_usable(self) -> bool {
        let ceiling = 2_f64.powi(-24) / f64::from(RESPONSE_FRAMES).sqrt();
        self.upper <= 3
            && (self.upper & 1 == 0 || self.source == ceiling)
            && (self.upper & 2 == 0 || self.capture == ceiling)
            && [self.source, self.capture]
                .into_iter()
                .all(|floor| floor > 0.0 && (10.0 * floor).is_finite())
    }
}

/// The caller must establish the exact sweep body and corresponding capture
/// interval on one clock. An included sync pilot is not accepted. Group delay
/// is left to the qualified impulse method, not a wrapped phase derivative.
pub fn qualified_sweep_response(
    source: &[f32],
    capture: &[f32],
    rate: u32,
    basis: PhaseBasis,
    floors: SweepNoiseFloor,
) -> Result<Vec<ResponseBin>, ResponseError> {
    // A delay of a complete FFT grid or longer is indistinguishable from
    // a shorter wrapped position here. Full downstream coverage still has
    // to be established by the caller before choosing the analysis span.
    let wraps_aperture = matches!(basis, PhaseBasis::Aligned { delay_samples }
        if delay_samples >= source.len() as f64);
    if source.len() != RESPONSE_FRAMES as usize || !floors.is_usable() || wraps_aperture {
        return Err(ResponseError::Invalid);
    }
    response_bins(source, capture, rate, basis, Some(floors))
}

/// Qualified response bound to the actual owner-issued ticket and one
/// independently observed capture identity. No UI state can relabel its bins.
pub struct QualifiedSweepObservation {
    ticket: MeasureTicket,
    capture_id: NonZeroU64,
    rate: u32,
    basis: PhaseBasis,
    source_digest: [u8; 32],
    bins: Vec<ResponseBin>,
}

impl QualifiedSweepObservation {
    pub fn from_capture(
        ticket: MeasureTicket,
        capture_id: NonZeroU64,
        source: &[f32],
        capture: &[f32],
        rate: u32,
        basis: PhaseBasis,
        floors: SweepNoiseFloor,
    ) -> Result<Self, ResponseError> {
        let bins = qualified_sweep_response(source, capture, rate, basis, floors)?;
        // The same ticket/rate/grid cannot turn a different emitted sweep
        // into a repeat. Compare the exact source body, not its label or level.
        let mut source_digest = Sha256::new();
        for sample in source {
            source_digest.update(sample.to_bits().to_le_bytes());
        }
        Ok(Self {
            ticket,
            capture_id,
            rate,
            basis,
            source_digest: source_digest.finalize().into(),
            bins,
        })
    }

    /// The caller selected a real downstream slice after the integer part
    /// of the measured delay. Compensate only the remaining fractional phase.
    pub fn from_aligned_capture(
        ticket: MeasureTicket,
        capture_id: NonZeroU64,
        source: &[f32],
        capture: &[f32],
        rate: u32,
        delay_samples: f64,
        floors: SweepNoiseFloor,
    ) -> Result<Self, ResponseError> {
        let residual = delay_samples.fract();
        if !delay_samples.is_finite()
            || !(0.0..=f64::from(rate) * 2.0).contains(&delay_samples)
            || !(0.0..1.0).contains(&residual)
        {
            return Err(ResponseError::Invalid);
        }
        let mut observation = Self::from_capture(
            ticket,
            capture_id,
            source,
            capture,
            rate,
            PhaseBasis::Aligned {
                delay_samples: residual,
            },
            floors,
        )?;
        observation.basis = PhaseBasis::Aligned { delay_samples };
        Ok(observation)
    }

    pub(crate) fn basis(&self) -> PhaseBasis {
        self.basis
    }

    pub fn bins(&self) -> &[ResponseBin] {
        &self.bins
    }
}

fn same_sweep_repeats(ticket: MeasureTicket, runs: [&QualifiedSweepObservation; 3]) -> bool {
    let [a, b, c] = runs;
    runs.iter().all(|run| {
        run.ticket == ticket
            && run.rate == a.rate
            && run.basis == a.basis
            && run.source_digest == a.source_digest
    }) && a.capture_id != b.capture_id
        && a.capture_id != c.capture_id
        && b.capture_id != c.capture_id
}

pub fn summarize_qualified_sweep_repeats(
    ticket: MeasureTicket,
    runs: [&QualifiedSweepObservation; 3],
) -> Result<Vec<RepeatedGain>, ResponseError> {
    if !same_sweep_repeats(ticket, runs) {
        return Err(ResponseError::Invalid);
    }
    summarize_gain_repeats(runs.map(QualifiedSweepObservation::bins))
}

/// §4-2 display projection, not U06's stricter reproducibility verdict.
/// Keeps the actual extrema of three comparable takes for the varying band.
/// Only the qualified, same-ticket gain bins can enter the plot.
pub fn present_qualified_sweep_gain(
    ticket: MeasureTicket,
    runs: [&QualifiedSweepObservation; 3],
    comparison_epoch: NonZeroU64,
) -> Result<Vec<PlotPoint>, ResponseError> {
    if !same_sweep_repeats(ticket, runs) {
        return Err(ResponseError::Invalid);
    }
    let [a, b, c] = runs;
    if a.bins.is_empty() || a.bins.len() != b.bins.len() || a.bins.len() != c.bins.len() {
        return Err(ResponseError::Invalid);
    }
    let mut previous_hz = -1.0;
    let mut plot = Vec::with_capacity(a.bins.len());
    for index in 0..a.bins.len() {
        let hz = a.bins[index].hz;
        if !hz.is_finite() || hz <= previous_hz || b.bins[index].hz != hz || c.bins[index].hz != hz
        {
            return Err(ResponseError::Invalid);
        }
        previous_hz = hz;
        let scope = RepeatPointScope {
            comparison_epoch: comparison_epoch.get(),
            sample_rate_hz: a.rate,
            frequency_hz: hz,
            unit: RepeatUnit::AmplitudeDb,
        };
        let takes = runs.map(|run| RepeatObservation {
            scope,
            capture_epoch: run.capture_id.get(),
            value: run.bins[index].gain_db,
        });
        plot.push(prepare_repeat_point(takes).map_err(|_| ResponseError::Invalid)?);
    }
    Ok(plot)
}

fn response_bins(
    source: &[f32],
    capture: &[f32],
    rate: u32,
    basis: PhaseBasis,
    floors: Option<SweepNoiseFloor>,
) -> Result<Vec<ResponseBin>, ResponseError> {
    if source.len() != capture.len()
        || !(32..=1 << 18).contains(&source.len())
        || !(8_000..=384_000).contains(&rate)
        || source.iter().chain(capture).any(|x| !x.is_finite())
    {
        return Err(ResponseError::Invalid);
    }
    let offset = match basis {
        PhaseBasis::Raw => 0.0,
        PhaseBasis::Aligned { delay_samples }
            if delay_samples.is_finite()
                && (0.0..=f64::from(rate) * 2.0).contains(&delay_samples) =>
        {
            delay_samples
        }
        PhaseBasis::Aligned { .. } => return Err(ResponseError::Invalid),
    };
    let n = source.len();
    let encode = |signal: &[f32]| {
        signal
            .iter()
            .map(|&sample| Complex::new(f64::from(sample), 0.0))
            .collect::<Vec<_>>()
    };
    let mut x = encode(source);
    let mut y = encode(capture);
    let fft = FftPlanner::<f64>::new().plan_fft_forward(n);
    let mut scratch = vec![Complex::default(); fft.get_inplace_scratch_len()];
    fft.process_with_scratch(&mut x, &mut scratch);
    fft.process_with_scratch(&mut y, &mut scratch);
    let peak = x[..=n / 2].iter().map(|z| z.norm()).fold(0.0, f64::max);
    if peak <= f64::EPSILON {
        return Err(ResponseError::NoReference);
    }
    let bin_hz = f64::from(rate) / n as f64;
    let mut previous: Option<f64> = None;
    let mut out = Vec::with_capacity(n / 2 + 1);
    for i in 0..=n / 2 {
        let hz = i as f64 * bin_hz;
        let mut bin = ResponseBin {
            hz,
            gain_db: None,
            phase_radians: None,
            group_delay_seconds: None,
        };
        // A bin with no provable reference content must not be interpolated.
        if floors.is_some()
            && !(RESPONSE_SWEEP_START_HZ..=f64::from(rate) * RESPONSE_SWEEP_RATE_FRACTION)
                .contains(&hz)
        {
            previous = None;
            out.push(bin);
            continue;
        }
        let pre_norm = x[i].norm();
        let post_norm = y[i].norm();
        let below_floor = floors.is_some_and(|floor| {
            pre_norm / n as f64 <= 10.0 * floor.source
                || post_norm / n as f64 <= 10.0 * floor.capture
        });
        if below_floor || pre_norm <= peak * 1.0e-7 || post_norm <= f64::EPSILON {
            previous = None;
        } else {
            let h = y[i] / x[i] * Complex::from_polar(1.0, TAU * i as f64 * offset / n as f64);
            let mut phase = h.arg();
            let mut gap = false;
            if let Some(prev) = previous {
                phase += ((prev - phase) / TAU).round() * TAU;
                gap = floors.is_some() && ambiguous_phase_edge(prev, phase);
            }
            // The amplitude is independent of an ambiguous phase unwrap.
            // The next qualified bin may start anew, but cannot connect the
            // display through this unproven half-turn.
            previous = (!gap).then_some(phase);
            // Remove the independent PRE and POST backgrounds in POWER,
            // not by subtracting absolute amplitudes or complex waveforms.
            // The 20 dB guard above precedes this operation on both sides.
            // Ratio form avoids squaring a large transform or subtracting
            // almost equal large values; a missing reference never becomes 0.
            let correction = floors.map_or(0.0, |floor| {
                let pre = if floor.upper & 1 != 0 {
                    0.
                } else {
                    (floor.source / (pre_norm / n as f64)).powi(2)
                };
                let post = if floor.upper & 2 != 0 {
                    0.
                } else {
                    (floor.capture / (post_norm / n as f64)).powi(2)
                };
                10.0 * ((1.0 - post) / (1.0 - pre)).log10()
            });
            let gain = 20.0 * h.norm().log10() + correction;
            bin.gain_db = gain.is_finite().then_some(gain);
            bin.phase_radians = previous;
        }
        out.push(bin);
    }
    if floors.is_some() {
        return Ok(out);
    }
    for i in 1..out.len() - 1 {
        if let (Some(left), Some(center), Some(right)) = (
            out[i - 1].phase_radians,
            out[i].phase_radians,
            out[i + 1].phase_radians,
        ) {
            // At a half-turn the neighboring phases admit either unwrap
            // direction. A centered difference must not turn that tie into
            // an apparently measured delay (including a false zero).
            if !ambiguous_phase_edge(left, center) && !ambiguous_phase_edge(center, right) {
                out[i].group_delay_seconds = Some((left - right) / (2.0 * TAU * bin_hz));
            }
        }
    }
    Ok(out)
}

pub(crate) fn ambiguous_phase_edge(a: f64, b: f64) -> bool {
    let tolerance = 32.0 * f64::EPSILON * a.abs().max(b.abs()).max(PI);
    ((b - a).abs() - PI).abs() <= tolerance
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum RepeatedGain {
    Measured { gain_db: f64, spread_db: f64 },
    Varying { spread_db: f64 },
    Unavailable,
}

/// Exactly three comparable takes of the same frequency grid. Do not infer
/// a line from one surviving take or average away a reproducibility failure.
pub fn summarize_gain_repeats(
    runs: [&[ResponseBin]; 3],
) -> Result<Vec<RepeatedGain>, ResponseError> {
    let length = runs[0].len();
    if length == 0 || runs.iter().any(|run| run.len() != length) {
        return Err(ResponseError::Invalid);
    }
    let mut result = Vec::with_capacity(length);
    let mut previous_hz = -1.0;
    for i in 0..length {
        let hz = runs[0][i].hz;
        if !hz.is_finite() || hz <= previous_hz || runs.iter().any(|run| run[i].hz != hz) {
            return Err(ResponseError::Invalid);
        }
        previous_hz = hz;
        let gains = runs.map(|run| run[i].gain_db);
        let [Some(a), Some(b), Some(c)] = gains else {
            result.push(RepeatedGain::Unavailable);
            continue;
        };
        if [a, b, c].iter().any(|db| !db.is_finite()) {
            result.push(RepeatedGain::Unavailable);
            continue;
        }
        const LIMIT_DB: f64 = 0.01;
        let low = a.min(b).min(c);
        let high = a.max(b).max(c);
        let spread_db = high - low;
        result.push(if !spread_db.is_finite() {
            RepeatedGain::Unavailable
        } else if spread_db + subtraction_roundoff(low, high, LIMIT_DB) < LIMIT_DB {
            // Add only the small observed offsets, not three potentially large
            // absolute values. Keep the average within the measured endpoints.
            let average = low + ((a - low) + (b - low) + (c - low)) / 3.0;
            RepeatedGain::Measured {
                gain_db: average.clamp(low, high),
                spread_db,
            }
        } else {
            RepeatedGain::Varying { spread_db }
        });
    }
    Ok(result)
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct StaticGain {
    pub input_rms_dbfs: f64,
    pub output_rms_dbfs: f64,
    pub gain_db: f64,
}

/// Inputs are the same selected, settled interval, not the entire stepped probe.
pub fn static_gain(source: &[f32], capture: &[f32]) -> Result<StaticGain, ResponseError> {
    if source.len() != capture.len() || source.is_empty() {
        return Err(ResponseError::Invalid);
    }
    // Validate and sum the same observation in one traversal. Validate both
    // sides before reporting a missing power reference on either side.
    let (pre_power, post_power) = source.iter().zip(capture).try_fold(
        (0.0, 0.0),
        |(pre_power, post_power), (&pre, &post)| {
            if !pre.is_finite() || !post.is_finite() {
                return Err(ResponseError::Invalid);
            }
            Ok((
                pre_power + f64::from(pre).powi(2),
                post_power + f64::from(post).powi(2),
            ))
        },
    )?;
    let power_db =
        |sum: f64| (sum > f64::MIN_POSITIVE).then(|| 10.0 * (sum / source.len() as f64).log10());
    let a = power_db(pre_power).ok_or(ResponseError::NoReference)?;
    let b = power_db(post_power).ok_or(ResponseError::NoReference)?;
    Ok(StaticGain {
        input_rms_dbfs: a,
        output_rms_dbfs: b,
        gain_db: b - a,
    })
}

#[cfg(test)]
mod tests;
