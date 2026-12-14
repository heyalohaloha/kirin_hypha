//! U05: non-realtime delay estimation from the separately verified pilot.
//! A result is a local candidate; this module does not publish PairDelay.
use crate::measure_presentation::repeats::subtraction_roundoff;
use crate::measure_probe_gate::Route;
use rustfft::{num_complex::Complex, FftPlanner};

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct PilotDelay {
    pub lag_samples: f64,
    pub normalized_peak: f64,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum DelayError {
    Invalid,
    NoProof,
    Ambiguous,
    Unstable,
}

const MIN_CORRELATION: f64 = 0.80;
const REMOTE_MARGIN: f64 = 0.01;

pub fn estimate_pilot_delay(
    reference: &[f32],
    captured: &[f32],
    rate: u32,
    max_lag: usize,
) -> Result<PilotDelay, DelayError> {
    estimate_pilot_delay_with_bin(reference, captured, rate, max_lag).map(|(delay, _)| delay)
}

/// The exact winning bin, before sub-sample interpolation. The two sides
/// of a half-sample tie cannot be distinguished from lag_samples alone.
pub fn estimate_pilot_delay_with_bin(
    reference: &[f32],
    captured: &[f32],
    rate: u32,
    max_lag: usize,
) -> Result<(PilotDelay, usize), DelayError> {
    if !(8_000..=384_000).contains(&rate)
        || !(32..=4096).contains(&reference.len())
        || max_lag > rate as usize * 2
    {
        return Err(DelayError::Invalid);
    }
    let n = reference.len();
    let capture = captured.get(..n + max_lag).ok_or(DelayError::Invalid)?;
    if reference.iter().chain(capture).any(|x| !x.is_finite()) {
        return Err(DelayError::Invalid);
    }
    let power = |x: f32| f64::from(x).powi(2);
    let reference_power = reference.iter().copied().map(power).sum::<f64>();
    if reference_power <= f64::EPSILON {
        return Err(DelayError::NoProof);
    }
    let size = (capture.len() + n - 1).next_power_of_two();
    let mut pilot = vec![Complex::new(0.0, 0.0); size];
    let mut signal = vec![Complex::new(0.0, 0.0); size];
    for (dst, src) in pilot.iter_mut().zip(reference) {
        dst.re = f64::from(*src);
    }
    for (dst, src) in signal.iter_mut().zip(capture) {
        dst.re = f64::from(*src);
    }
    let mut planner = FftPlanner::<f64>::new();
    let forward = planner.plan_fft_forward(size);
    forward.process(&mut pilot);
    forward.process(&mut signal);
    for (bin, pilot_bin) in signal.iter_mut().zip(pilot) {
        *bin *= pilot_bin.conj();
    }
    planner.plan_fft_inverse(size).process(&mut signal);

    let mut window_power = capture[..n].iter().copied().map(power).sum::<f64>();
    let mut scores = Vec::with_capacity(max_lag + 1);
    for lag in 0..=max_lag {
        if lag > 0 {
            window_power += power(capture[lag + n - 1]) - power(capture[lag - 1]);
        }
        let score = if window_power <= f64::EPSILON {
            0.0
        } else {
            (signal[lag].re.abs() / size as f64 / (reference_power * window_power).sqrt()).min(1.0)
        };
        scores.push(score);
    }
    let (chosen, score) = scores
        .iter()
        .copied()
        .enumerate()
        .max_by(|a, b| a.1.total_cmp(&b.1))
        .ok_or(DelayError::NoProof)?;
    if score < MIN_CORRELATION {
        return Err(DelayError::NoProof);
    }
    if scores.iter().enumerate().any(|(lag, &other)| {
        let distance = lag.abs_diff(chosen);
        // Two adjacent equal samples can bracket one fractional peak.
        // A tie spanning more than that does not prove a unique arrival.
        (distance > 1 && score - other <= 8.0 * f64::EPSILON)
            || (distance > 2 && other >= score - REMOTE_MARGIN)
    }) {
        return Err(DelayError::Ambiguous);
    }
    // The FFT and rolling energy locate a candidate. Recheck the much
    // smaller nominated aperture directly before admitting its evidence.
    let direct_score = |lag: usize| {
        let (dot, energy) = reference
            .iter()
            .zip(&capture[lag..lag + n])
            .fold((0.0_f64, 0.0_f64), |(dot, energy), (&r, &x)| {
                (dot + f64::from(r) * f64::from(x), energy + power(x))
            });
        if energy <= f64::EPSILON {
            0.0
        } else {
            (dot.abs() / (reference_power * energy).sqrt()).min(1.0)
        }
    };
    let observed = direct_score(chosen);
    if observed < MIN_CORRELATION || (observed - score).abs() > REMOTE_MARGIN {
        return Err(DelayError::NoProof);
    }
    let left = chosen.checked_sub(1).map(direct_score);
    let right = (chosen < max_lag).then(|| direct_score(chosen + 1));
    if left
        .into_iter()
        .chain(right)
        .any(|peak| peak - observed > 8.0 * f64::EPSILON)
    {
        return Err(DelayError::Ambiguous);
    }
    let fraction = if let (Some(left), Some(right)) = (left, right) {
        let curvature = left - 2.0 * observed + right;
        if curvature < -1.0e-12 {
            (0.5 * (left - right) / curvature).clamp(-0.5, 0.5)
        } else {
            0.0
        }
    } else {
        0.0
    };
    Ok((
        PilotDelay {
            lag_samples: chosen as f64 + fraction,
            normalized_peak: observed,
        },
        chosen,
    ))
}

fn consistent_delay(runs: [PilotDelay; 3]) -> Result<f64, DelayError> {
    if runs.iter().any(|run| {
        !run.lag_samples.is_finite()
            || run.lag_samples < 0.0
            || !(MIN_CORRELATION..=1.0).contains(&run.normalized_peak)
    }) {
        return Err(DelayError::NoProof);
    }
    let mut lags = runs.map(|run| run.lag_samples);
    lags.sort_by(f64::total_cmp);
    const STRICT_SPREAD_SAMPLES: f64 = 1.0;
    let spread = lags[2] - lags[0];
    if spread + subtraction_roundoff(lags[0], lags[2], STRICT_SPREAD_SAMPLES)
        >= STRICT_SPREAD_SAMPLES
    {
        return Err(DelayError::Unstable);
    }
    Ok(lags[1])
}

/// Non-RT result tagged with the callback capture epoch and actual sample rate.
/// This is evidence for one take, not permission to render or write PairDelay.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct PilotTake {
    route: Route,
    rate_hz: u32,
    capture_epoch: u64,
    delay: PilotDelay,
}

impl PilotTake {
    /// Measured lag for checking whether the acquired interval contains the response tail.
    pub fn lag_samples(self) -> f64 {
        self.delay.lag_samples
    }

    pub(crate) fn sample_rate_hz(&self) -> u32 {
        self.rate_hz
    }

    pub(crate) fn capture_epoch(&self) -> u64 {
        self.capture_epoch
    }

    pub fn from_capture(
        route: Route,
        capture_epoch: u64,
        rate_hz: u32,
        reference: &[f32],
        captured: &[f32],
        max_lag: usize,
    ) -> Result<Self, DelayError> {
        if capture_epoch == 0
            || route.plan == 0
            || route.prepare_epoch == 0
            || route.exact_pair == 0
        {
            return Err(DelayError::Invalid);
        }
        let delay = estimate_pilot_delay(reference, captured, rate_hz, max_lag)?;
        Ok(Self {
            route,
            rate_hz,
            capture_epoch,
            delay,
        })
    }
}

/// Requires three different capture epochs for the same route and rate.
/// Acceptance by the user and publishing into PairDelay remain separate.
pub fn consistent_pilot_takes(takes: [PilotTake; 3]) -> Result<f64, DelayError> {
    let [a, b, c] = takes;
    if b.route != a.route
        || c.route != a.route
        || b.rate_hz != a.rate_hz
        || c.rate_hz != a.rate_hz
        || a.capture_epoch == b.capture_epoch
        || a.capture_epoch == c.capture_epoch
        || b.capture_epoch == c.capture_epoch
    {
        return Err(DelayError::NoProof);
    }
    consistent_delay(takes.map(|take| take.delay))
}

#[cfg(test)]
mod tests;
