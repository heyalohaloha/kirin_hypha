//! U05: non-realtime delay estimation from the separately verified pilot.
//! A result is a local candidate; this module does not publish PairDelay.
use crate::measure_presentation::repeats::subtraction_roundoff;
use crate::measure_probe_gate::Route;
use rustfft::{num_complex::Complex, FftPlanner};
#[path = "measure_probe_clock_trend.rs"]
pub mod clock_trend;
#[path = "measure_probe_delay_phase.rs"]
mod phase;
#[path = "measure_probe_delay/reading.rs"]
mod reading;
#[path = "measure_probe_delay/ripple.rs"]
mod ripple;
use reading::bands_apart;
pub use reading::{delay_reading, DelayReading};

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct PilotDelay {
    /// Never negative: a peak within `PHASE_LEAD_SECONDS` before the pilot
    /// reads as 0.
    pub lag_samples: f64,
    pub normalized_peak: f64,
    /// The two strongest arrivals, when a second one stands apart at 0.7 of
    /// the first or more. The pilot then does not say which is "the" delay.
    pub two_arrivals: Option<[usize; 2]>,
    pub frequency_range: Option<[f64; 2]>,
    pub frequency_bands: u8,
    /// The fraction of `lag_samples` is proven: the three bands and the
    /// correlation peak all give it within 0.05 sample.
    pub fraction_held: bool,
}

/// Where a capture is cut for a measured lag (the nearest sample), and what is
/// then left for the phase, signed (-0.5..=0.5). Cutting and phase correction
/// must both come from here: a floor would take 9 for a lag of 9.958.
pub fn split_lag(lag_samples: f64) -> (f64, f64) {
    let whole = lag_samples.round();
    (whole, lag_samples - whole)
}

const OTHER_ARRIVAL: f64 = 0.7;
// The score has to fall this far below the other peak in between: less is the
// ripple of one broad peak, not a second one.
const VALLEY: f64 = 0.98;

/// The strongest other peak of `scores` that stands apart from `chosen`.
fn other_arrival(scores: &[f64], chosen: usize) -> Option<usize> {
    let top = *scores.get(chosen)?;
    let mut best: Option<(usize, f64)> = None;
    let after: &mut dyn Iterator<Item = usize> = &mut (chosen + 1..scores.len());
    let before: &mut dyn Iterator<Item = usize> = &mut (0..chosen).rev();
    for side in [after, before] {
        let mut low = top;
        for lag in side {
            let score = scores[lag];
            low = low.min(score);
            let peak = (lag == 0 || score >= scores[lag - 1])
                && scores.get(lag + 1).is_none_or(|&next| score >= next);
            if peak
                && score >= OTHER_ARRIVAL * top
                && low <= VALLEY * score
                && best.is_none_or(|(_, held)| score > held)
            {
                best = Some((lag, score));
            }
        }
    }
    best.map(|(lag, _)| lag)
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum DelayError {
    Invalid,
    NoProof,
    Ambiguous,
    Unstable,
    OutOfRange,
}

const MIN_CORRELATION: f64 = 0.80;
/// Crossovers and steep filters turn the phase of a pilot that arrives whole:
/// a five-band LR4 split leaves 0.49, a low pass at 300 Hz 0.46. Such an arrival
/// still stands alone, while unrelated sound scores alike at many lags.
const MIN_TURNED_CORRELATION: f64 = 0.25;
const TURNED_SPREAD_SECONDS: f64 = 0.005;
const REMOTE_MARGIN: f64 = 0.01;
const SILENT_WINDOW: f64 = 1.0e-12; // 120 dB below the loudest window
/// No sound returns before it is sent, so a peak a little ahead of the pilot is
/// the phase lead of a minimum-phase boost of the highs. A +18 dB shelf at
/// 5 kHz leads the first mark by 50 to 54 us; further ahead stays out of range.
const PHASE_LEAD_SECONDS: f64 = 60.0e-6;
/// Behind an EQ alone a side lobe can count as a second arrival, up to 164 us
/// from the peak in the product's windows; one further off than this is real.
const SIDE_LOBE_SECONDS: f64 = 200.0e-6;
const LONGEST_WINDOW: usize = 4_096;
/// The stand-alone mark lasts 0.2 s.
const MARKS_PER_SECOND: usize = 5;
/// Samples searched before the pilot: at first, and then beyond the lead.
const LEFT_MARGIN: usize = 8;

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
    if reference.len() > LONGEST_WINDOW {
        return Err(DelayError::Invalid);
    }
    estimate(reference, captured, rate, max_lag, &mut None)
}

/// The same over the whole stand-alone mark, all its frequencies at once. The
/// middle of that mark holds only part of the band above 48 kHz, where a boost
/// can leave it several nearly equal peaks; the whole mark has one.
pub fn estimate_whole_mark_delay_with_bin(
    mark: &[f32],
    captured: &[f32],
    rate: u32,
    max_lag: usize,
) -> Result<(PilotDelay, usize), DelayError> {
    estimate(mark, captured, rate, max_lag, &mut None)
}

/// `two` is filled as soon as the arrivals are scored, also when no single
/// delay is then admitted.
///
/// The search starts `LEFT_MARGIN` samples before the pilot. Only a peak that
/// this finds ahead of the pilot is searched again from further back, so what
/// is read otherwise does not depend on the wider span.
fn estimate(
    reference: &[f32],
    captured: &[f32],
    rate: u32,
    max_lag: usize,
    two: &mut Option<[usize; 2]>,
) -> Result<(PilotDelay, usize), DelayError> {
    let (mut found, bin) = search(reference, captured, rate, max_lag, LEFT_MARGIN, two)?;
    if found.lag_samples >= -0.5 {
        found.lag_samples = found.lag_samples.max(0.);
        return Ok((found, bin));
    }
    let lead = f64::from(rate) * PHASE_LEAD_SECONDS;
    let left = lead.ceil() as usize + LEFT_MARGIN;
    let (mut found, _) = search(reference, captured, rate, max_lag, left, &mut None)
        .map_err(|_| DelayError::OutOfRange)?;
    // A side lobe taken for the peak has all its bands at the true arrival, far
    // ahead; behind an EQ the latest band stays near 0, however the low ones read.
    let apart = found.two_arrivals.is_some_and(|[_, other]| {
        other as f64 - found.lag_samples > f64::from(rate) * SIDE_LOBE_SECONDS
    });
    let admitted = !apart
        && (-lead..-0.5).contains(&found.lag_samples)
        && found
            .frequency_range
            .is_some_and(|range| range[1] >= -2.0 * lead);
    if !admitted {
        return Err(DelayError::OutOfRange);
    }
    // Rounded up to 0: no proof of where within a sample, and a side lobe
    // names no second arrival.
    found.lag_samples = 0.;
    found.fraction_held = false;
    found.two_arrivals = None;
    Ok((found, 0))
}

/// The strongest arrival from `left` samples before the pilot on; its
/// `lag_samples` is as found, also when negative.
fn search(
    reference: &[f32],
    captured: &[f32],
    rate: u32,
    max_lag: usize,
    left_span: usize,
    two: &mut Option<[usize; 2]>,
) -> Result<(PilotDelay, usize), DelayError> {
    if !(8_000..=384_000).contains(&rate)
        || !(32..=LONGEST_WINDOW.max(rate as usize / MARKS_PER_SECOND)).contains(&reference.len())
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
    // Only pilot correlation may be extended before the observed span. The
    // synthetic zeros are not returned samples or an audio/route proof.
    let mut padded = vec![0_f32; left_span];
    padded.extend_from_slice(capture);
    let capture = padded.as_slice();
    let search_end = max_lag + left_span;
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
    let mut powers = Vec::with_capacity(search_end + 1);
    powers.push(window_power);
    for lag in 1..=search_end {
        window_power += power(capture[lag + n - 1]) - power(capture[lag - 1]);
        powers.push(window_power);
    }
    // A running sum keeps the rounding of its loudest window. In the last decay of
    // a filter, far below anything a return can be, that rounding is all there is
    // and would score as a perfect match.
    let floor = powers.iter().fold(0.0_f64, |p, x| p.max(*x)) * SILENT_WINDOW;
    let scores: Vec<_> = powers
        .iter()
        .enumerate()
        .map(|(lag, &window_power)| {
            if window_power <= floor.max(f64::EPSILON) {
                0.0
            } else {
                (signal[lag].re.abs() / size as f64 / (reference_power * window_power).sqrt())
                    .min(1.0)
            }
        })
        .collect();
    let (chosen, score) = scores
        .iter()
        .copied()
        .enumerate()
        .max_by(|a, b| a.1.total_cmp(&b.1))
        .ok_or(DelayError::NoProof)?;
    *two = other_arrival(&scores, chosen)
        .map(|other| [chosen, other].map(|lag| lag.saturating_sub(left_span)));
    let near = (f64::from(rate) * TURNED_SPREAD_SECONDS) as usize;
    let alone = || {
        let far = |(lag, &other): (usize, &f64)| lag.abs_diff(chosen) > near && 2.0 * other > score;
        !scores.iter().enumerate().any(far)
    };
    // A turned phase also leaves nearly equal peaks next to each other.
    let (needed, blur) = if score < MIN_CORRELATION && alone() {
        (MIN_TURNED_CORRELATION, near)
    } else {
        (MIN_CORRELATION, 2)
    };
    if score < needed {
        return Err(DelayError::NoProof);
    }
    if scores.iter().enumerate().any(|(lag, &other)| {
        let distance = lag.abs_diff(chosen);
        // Two adjacent equal samples can bracket one fractional peak.
        // A tie spanning more than that does not prove a unique arrival.
        (distance > 1.max(blur / 2) && score - other <= 8.0 * f64::EPSILON)
            || (distance > blur && other >= score - REMOTE_MARGIN)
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
    if observed < needed || (observed - score).abs() > REMOTE_MARGIN {
        return Err(DelayError::NoProof);
    }
    let left = chosen.checked_sub(1).map(direct_score);
    let right = (chosen < search_end).then(|| direct_score(chosen + 1));
    if left
        .into_iter()
        .chain(right)
        .any(|peak| peak - observed > 8.0 * f64::EPSILON)
    {
        return Err(DelayError::Ambiguous);
    }
    let fraction = if let (Some(_), Some(_)) = (left, right) {
        // Interpolate over one and the same stretch: the pilot's own place in
        // the capture, at the chosen lag. A neighbour that reaches one sample
        // past it would otherwise take in whatever follows the pilot.
        let own = &capture[chosen..chosen + n];
        let energy: f64 = own.iter().copied().map(power).sum();
        let scale = (reference_power * energy).sqrt();
        let dot = |r: &[f32], x: &[f32]| {
            let sum: f64 = r
                .iter()
                .zip(x)
                .map(|(&r, &x)| f64::from(r) * f64::from(x))
                .sum();
            sum.abs() / scale
        };
        let left = dot(&reference[1..], own);
        let right = dot(reference, &own[1..]);
        let curvature = left - 2.0 * observed + right;
        if curvature < -1.0e-12 {
            (0.5 * (left - right) / curvature).clamp(-0.5, 0.5)
        } else {
            0.0
        }
    } else {
        0.0
    };
    let before = chosen.checked_sub(1).map_or(0., |i| capture[i]);
    let fit = phase::fit(
        reference,
        &capture[chosen..chosen + n],
        before,
        rate,
        chosen as f64 - left_span as f64,
        fraction,
    );
    let lag = chosen as f64 - left_span as f64 + fit.refine.unwrap_or(fraction);
    Ok((
        PilotDelay {
            lag_samples: lag,
            normalized_peak: observed,
            two_arrivals: *two,
            frequency_range: fit.range,
            frequency_bands: fit.count,
            fraction_held: fit.held,
        },
        chosen.saturating_sub(left_span),
    ))
}

/// How far the arrival of one unchanged path may move: tape flutter, and the
/// crossovers of a multiband compressor that works. A changed path moves further.
pub fn same_path_samples(rate: u32) -> f64 {
    f64::from(rate) * 0.002
}

/// Compare proven beginning/end pilot delays from the same physical take.
pub fn same_take_clock_stable(first: f64, last: f64) -> bool {
    first.is_finite()
        && last.is_finite()
        && first >= 0.
        && last >= 0.
        && (last - first).abs() <= 0.1
}

fn consistent_delay(runs: [PilotDelay; 3], limit: f64) -> Result<f64, DelayError> {
    if runs.iter().any(|run| {
        !run.lag_samples.is_finite()
            || run.lag_samples < 0.0
            || !(MIN_TURNED_CORRELATION..=1.0).contains(&run.normalized_peak)
    }) {
        return Err(DelayError::NoProof);
    }
    let mut lags = runs.map(|run| run.lag_samples);
    lags.sort_by(f64::total_cmp);
    let spread = lags[2] - lags[0];
    if spread + subtraction_roundoff(lags[0], lags[2], limit) >= limit {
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
    /// Samples to a second path that only the size of this take shows.
    behind: Option<usize>,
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
        // Behind crossovers the arrival is late enough that the loud body already
        // fills the end of the mark. Its middle half is clear of the body.
        let clear = reference.len() / 4..reference.len() - reference.len() / 4;
        let mut two = None;
        let delay = estimate(reference, captured, rate_hz, max_lag, &mut two)
            .map(|(delay, _)| delay)
            .or_else(|error| {
                if error == DelayError::OutOfRange {
                    return Err(error);
                }
                let middle = captured.get(clear.start..).filter(|_| clear.len() >= 1_024);
                let middle = middle.ok_or(error)?;
                // Half the pilot has half the band and can merge two arrivals
                // that the whole pilot told apart: keep what the whole saw.
                estimate_pilot_delay(&reference[clear.clone()], middle, rate_hz, max_lag).map(
                    |mut delay| {
                        delay.two_arrivals = delay.two_arrivals.or(two);
                        delay
                    },
                )
            })?;
        let first = delay.lag_samples.round() as usize;
        let behind = ripple::second_path(reference, captured, rate_hz, first)
            .filter(|_| delay.two_arrivals.is_none());
        Ok(Self {
            route,
            rate_hz,
            capture_epoch,
            delay,
            behind,
        })
    }
}

/// Requires three different capture epochs for the same route and rate.
/// Acceptance by the user and publishing into PairDelay remain separate.
pub fn consistent_pilot_takes(takes: [PilotTake; 3]) -> Result<f64, DelayError> {
    const STRICT_SPREAD_SAMPLES: f64 = 1.0;
    middle_delay(takes, STRICT_SPREAD_SAMPLES)
}

/// The middle arrival of one unchanged path that may move within itself.
/// Never a calibration: that needs `consistent_pilot_takes`.
pub fn same_path_takes(takes: [PilotTake; 3]) -> Result<f64, DelayError> {
    middle_delay(takes, same_path_samples(takes[0].rate_hz))
}

fn middle_delay(takes: [PilotTake; 3], limit: f64) -> Result<f64, DelayError> {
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
    consistent_delay(takes.map(|take| take.delay), limit)
}

#[cfg(test)]
mod tests;
