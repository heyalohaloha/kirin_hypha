//! Has a level finished moving? Three readings of consecutive equal windows at
//! the end of one played tone, and short local readings inside them, judged
//! without knowing the time constants.
//!
//! One play cannot tell apart two returns in opposite directions that turn
//! inside the windows: they can pass as one value away from the end.

/// Returns in one direction that settle within twice this time are bounded by
/// the readings; a slower one can hide up to (its time / 500) dB under a
/// 0.02 dB line.
const SLOWEST_RETURN_SECONDS: f64 = 5.0;
/// Steps no larger than this are arithmetic rounding and have no direction.
const ROUNDING_DB: f64 = 1e-9;
/// A step this small has no direction to follow. Takes that repeat bit for bit
/// leave a noise of zero, yet the windows of a settled level still differ: by up
/// to 4e-7 dB from the rounding of 32 bit samples, 2e-5 dB from 24 bit samples at
/// -60 dBFS, and 1.6e-4 dB from the ripple of a compressor (REAPER's ReaComp, 4:1
/// at 1016 Hz). The slowest return still bounds the step, to 0.02 dB. What this
/// can hide is the turn named above, and less of it than a turn with one step
/// each way, which passes with steps of up to 3e-4 dB.
const READING_FLOOR_DB: f64 = 2e-4;

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Readings<'a> {
    /// The three windows in time order.
    pub windows: [f64; 3],
    /// Standard deviation of each window from its fit residual.
    pub sigmas: [f64; 3],
    /// Seconds from one window to the next.
    pub hop: f64,
    /// Short readings across the three windows (25 ms, or one period if longer).
    pub local: &'a [f64],
    pub local_sigma: f64,
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub enum Settling {
    /// The last window is the value.
    Single(f64),
    /// Still coming to rest.
    Settling { low: f64, high: f64 },
    /// Changing back and forth; the range is what was seen.
    Moving { low: f64, high: f64 },
    /// Noise keeps this from settling on one value.
    Noise { low: f64, high: f64 },
}

/// Internal evidence only: no exchange or stored-state changes.
#[derive(Debug, Clone, Copy, PartialEq)]
pub(super) struct NoiseRange {
    pub observed_low: f64,
    pub observed_high: f64,
    pub sigma: f64,
    pub extension: f64,
}

impl NoiseRange {
    pub(super) fn bounds(self) -> (f64, f64) {
        let extra = self.extension + 3.0 * self.sigma;
        (self.observed_low - extra, self.observed_high + extra)
    }
}

/// The original scalar/settling rule remains authoritative.
pub fn settle(r: Readings<'_>, limit: f64, local_limit: f64) -> Option<Settling> {
    settle_with_evidence(r, limit, local_limit).map(|(state, _)| state)
}

pub(super) fn settle_with_evidence(
    r: Readings<'_>,
    limit: f64,
    local_limit: f64,
) -> Option<(Settling, NoiseRange)> {
    let numbers = r.windows.iter().chain(&r.sigmas).chain(r.local);
    if !numbers.chain([&r.local_sigma]).all(|v| v.is_finite())
        || r.sigmas.iter().any(|&s| s < 0.0)
        || r.local_sigma < 0.0
        || r.local.is_empty()
        || !(r.hop > 0.0 && limit > 0.0 && local_limit > 0.0)
    {
        return None;
    }
    let [g1, g2, g3] = r.windows;
    let (d1, d2) = (g2 - g1, g3 - g2);
    let wide1 = 3.0 * r.sigmas[0].hypot(r.sigmas[1]);
    let wide2 = 3.0 * r.sigmas[1].hypot(r.sigmas[2]);
    // What could still come if every return is no slower than the slowest one.
    let slow = (d2.abs() + wide2) * SLOWEST_RETURN_SECONDS / r.hop;
    // A movement in one direction, and what still comes if it goes on
    // shrinking as it has.
    let one_way =
        d1 * d2 > 0.0 && d1.abs() > wide1.max(ROUNDING_DB) && d2.abs() > wide2.max(ROUNDING_DB);
    let mut geometric = 0.0;
    let mut growing = false;
    if one_way && d2.abs() > READING_FLOOR_DB {
        let ratio = d2 / d1;
        if ratio >= 1.0 {
            growing = true;
        } else {
            geometric = d2.abs() * ratio / (1.0 - ratio);
        }
    }
    let spread = g1.max(g2).max(g3) - g1.min(g2).min(g3);
    let rest = slow.max(geometric);
    let rested = !growing && spread <= limit && 2.0 * rest <= limit;
    let (least, most) = r
        .local
        .iter()
        .fold((f64::INFINITY, f64::NEG_INFINITY), |(a, b), &v| {
            (a.min(v), b.max(v))
        });
    let still = most - least <= local_limit + 6.4 * r.local_sigma;
    let (low, high) = (g3 - 2.0 * rest, g3 + 2.0 * rest);
    let state = match (rested, still) {
        (true, true) => Settling::Single(g3),
        (false, _) if one_way => Settling::Settling { low, high },
        (_, false) => Settling::Moving {
            low: least,
            high: most,
        },
        _ => Settling::Noise { low, high },
    };
    let bounds = NoiseRange {
        observed_low: least.min(g1.min(g2).min(g3)),
        observed_high: most.max(g1.max(g2).max(g3)),
        sigma: r.sigmas.into_iter().fold(r.local_sigma, f64::max),
        extension: 2.0 * rest,
    };
    Some((state, bounds))
}

#[cfg(test)]
#[path = "settle_tests.rs"]
mod tests;
