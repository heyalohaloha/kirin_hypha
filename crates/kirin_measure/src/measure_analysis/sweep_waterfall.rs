//! Observed linear impulse only. No extrapolated decay, filter or probe change.
use super::{Complex, FftPlanner, PI};
use crate::measure_offline::decay::WindowFloor;

/// Time (ms), observed band bins, and whether the window still covers the direct peak.
pub type Waterfall = Vec<(f64, Vec<(f64, Option<f64>)>, bool)>;
// Sized in samples to the impulse the sweep really leaves (about 9,000 to
// 10,000 samples at every rate), without lengthening the take: a 2048 sample
// Hann window (bins of rate / 2048: 23 Hz at 48 kHz, 47 Hz at 96 kHz), rows at
// least 256 samples apart, as many rows as fit, at most 16.
const N: usize = 2048;
const HOP: usize = 256;
const ROWS: usize = 16;
const MIN_ROWS: usize = 4;

/// What is known besides the common bound: the floor of one window between
/// two frequencies, and the record of a flat path, whose band limit alone
/// rings for a long time at the low end.
#[derive(Clone, Copy)]
pub(super) struct Local<'a> {
    pub(super) limit: WindowFloor<'a>,
    pub(super) ideal: Option<&'a [f64]>,
}

#[cfg(test)]
const COMMON: Local<'static> = Local {
    limit: &|_, _, _| None,
    ideal: None,
};

/// A later line must stand this far (dB) above what a flat path leaves there.
const OVER_IDEAL_DB: f64 = 20.;

#[cfg(test)]
pub(super) fn from_impulse(
    ir: &[f64],
    rate: f64,
    peak: usize,
    tolerance: f64,
) -> Option<Waterfall> {
    from_impulse_with(ir, rate, peak, tolerance, COMMON)
}

pub(super) fn from_impulse_with(
    ir: &[f64],
    rate: f64,
    peak: usize,
    tolerance: f64,
    local: Local<'_>,
) -> Option<Waterfall> {
    if !rate.is_finite()
        || !(8_000. ..=384_000.).contains(&rate)
        || !tolerance.is_finite()
        || tolerance <= 0.
        || !ir.iter().all(|x| x.is_finite())
        || ir.get(peak)?.abs() <= 10. * tolerance
    {
        return None;
    }
    let start = peak.checked_sub(N / 2)?;
    let steps = ir.len().checked_sub(start + N)? / HOP;
    let count = (steps + 1).min(ROWS);
    if count < MIN_ROWS {
        return None;
    }
    let hann = (0..N)
        .map(|i| 0.5 - 0.5 * (2. * PI * i as f64 / N as f64).cos())
        .collect::<Vec<_>>();
    let bins_per_hz = N as f64 / rate;
    let factor = 2_f64.powf(1. / 6.);
    // The linear Sweep tapers in the top 4% of its supported band. As for
    // DECAY, a complete band's level must not include that transition.
    let settled_upper_hz = rate * super::RESPONSE_SWEEP_RATE_FRACTION * 0.96;
    let limits = super::FREQ[1..]
        .iter()
        .map(|&hz| {
            if hz * factor >= settled_upper_hz {
                return (hz, 0, 0); // Keep the axis entry, but not a measured value.
            }
            let lo = ((hz / factor) * bins_per_hz).ceil() as usize;
            let hi = ((hz * factor) * bins_per_hz).ceil() as usize;
            (hz, lo.max(1), hi.min(N / 2))
        })
        .collect::<Vec<_>>();
    // Each band's own floor, where the excitation and the quiet output are known.
    let own = limits
        .iter()
        .map(|&(_, lo, hi)| {
            let (low, high) = (lo as f64 / bins_per_hz, hi as f64 / bins_per_hz);
            (hi > lo).then(|| (local.limit)(&hann, low, high))?
        })
        .collect::<Vec<_>>();
    let resolution_power = (tolerance * hann.iter().sum::<f64>()).powi(2);
    // With the same per-sample tolerance as the coherent bound, Parseval and
    // real-signal symmetry also bound the *total* positive-frequency power.
    let bounded_power =
        tolerance.powi(2) * hann.iter().map(|w| w * w).sum::<f64>() * (N as f64 * 0.5);
    // The same rows of the flat path, read with no floor at all.
    let flat = match local.ideal {
        Some(record) => {
            let none = Local {
                limit: &|_, _, _| Some(0.),
                ideal: None,
            };
            Some(from_impulse_with(record, rate, peak, 1e-30, none)?)
        }
        None => None,
    };
    let fft = FftPlanner::<f64>::new().plan_fft_forward(N);
    let mut spectrum = vec![Complex::new(0., 0.); N];
    let mut out = Vec::with_capacity(count);
    let mut reference = None;
    for row in 0..count {
        let offset = row * steps / (count - 1) * HOP;
        let observed = ir.get(start + offset..start + offset + N)?;
        for ((z, &v), &window) in spectrum.iter_mut().zip(observed).zip(&hann) {
            *z = Complex::new(v * window, 0.);
        }
        if crate::measure_cancel::cancelled() {
            return None;
        }
        fft.process(&mut spectrum);
        let powers = limits
            .iter()
            .zip(&own)
            .map(|(&(_, lo, hi), own)| {
                if hi <= lo {
                    return None;
                }
                let power = spectrum
                    .get(lo..hi)?
                    .iter()
                    .map(Complex::norm_sqr)
                    .sum::<f64>()
                    / (hi - lo) as f64;
                let row_floor = if let Some(own) = own {
                    own * own
                } else if row == 0 {
                    // Keep the original first-row reference requirement.
                    resolution_power
                } else {
                    band_resolution_power(resolution_power, bounded_power, hi - lo)
                };
                (power.is_finite() && power > row_floor).then_some(power)
            })
            .collect::<Vec<_>>();
        if row == 0 {
            reference = powers.iter().flatten().copied().reduce(f64::max);
        }
        let reference = reference?;
        let mut values: Vec<_> = limits
            .iter()
            .zip(powers)
            .map(|(&(hz, _, _), power)| {
                (
                    hz,
                    power.map(|p| (1000. * (p / reference).log10()).round() / 100.),
                )
            })
            .collect();
        if let (Some(flat), Some(first)) = (&flat, out.first()) {
            let first: &(f64, Vec<(f64, Option<f64>)>, bool) = first;
            for (i, value) in values.iter_mut().enumerate() {
                let ringing = flat[row].1[i].1.zip(flat[0].1[i].1);
                let kept = match (value.1, first.1[i].1, ringing) {
                    (Some(v), Some(v0), Some((g, g0))) => v - v0 > g - g0 + OVER_IDEAL_DB,
                    // Nothing to compare the direct sound with: not claimed.
                    (Some(_), None, _) => false,
                    _ => true,
                };
                if !kept {
                    value.1 = None;
                }
            }
        }
        let ms = (10_000. * offset as f64 / rate).round() / 10.;
        // Its center moves by offset, but its leading edge is still at or
        // before the direct peak for the first half-window. Keep the evidence
        // in a distinct band, including the zero-weight Hann boundary.
        out.push((ms, values, offset <= N / 2));
    }
    Some(out)
}

fn heard_to_the_end(rows: &Waterfall) -> bool {
    rows.last()
        .is_some_and(|row| row.1.iter().any(|band| band.1.is_some()))
}

#[cfg(test)]
pub(super) fn over_what_is_heard(
    record: &[f64],
    base: usize,
    rate: f64,
    peak: usize,
    tolerance: f64,
) -> Option<(usize, Waterfall)> {
    over_what_is_heard_with(record, base, rate, peak, tolerance, COMMON)
}

/// Rows over as long a stretch as the last row still hears something. `record`
/// starts like the short impulse of `base` samples, with the direct sound in the
/// middle of those; the part after it is tried once, twice and four times, so a
/// straight path or a short room keeps its fine rows and a long one is followed.
/// Returns the multiple chosen with the rows.
pub(super) fn over_what_is_heard_with(
    record: &[f64],
    base: usize,
    rate: f64,
    peak: usize,
    tolerance: f64,
    local: Local<'_>,
) -> Option<(usize, Waterfall)> {
    let half = base / 2;
    let mut chosen: Option<(usize, Waterfall)> = None;
    for times in [1, 2, 4] {
        let len = (half + times * half).min(record.len());
        let local = Local {
            limit: local.limit,
            ideal: match local.ideal {
                Some(flat) => Some(flat.get(..len)?),
                None => None,
            },
        };
        let rows = from_impulse_with(record.get(..len)?, rate, peak, tolerance, local);
        match (rows, &chosen) {
            // Too short for lines at this rate: the next length may draw them.
            (None, None) => continue,
            (Some(rows), None) => chosen = Some((times, rows)),
            (Some(rows), Some(_)) if heard_to_the_end(&rows) => chosen = Some((times, rows)),
            _ => break,
        }
        if !chosen
            .as_ref()
            .is_some_and(|(_, rows)| heard_to_the_end(rows))
        {
            break;
        }
    }
    chosen
}

fn band_resolution_power(coherent: f64, bounded: f64, bins: usize) -> f64 {
    // The band enumerates neither DC nor Nyquist. Dividing the positive
    // total by the count bounds its mean, including fully coherent noise.
    coherent.min(bounded / bins as f64)
}

#[cfg(test)]
#[path = "sweep_waterfall_tests.rs"]
mod tests;
