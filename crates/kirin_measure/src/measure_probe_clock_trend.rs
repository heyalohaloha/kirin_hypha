//! Observed body clock/independent arrival coordinates only. Does not change
//! the capture alignment, routing, pilot or ordinary audio.
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Trend {
    Stable,
    Linear { ppm: f64, middle_error_samples: f64 },
    Unstable,
}
pub fn classify(points: &[(i64, f64)]) -> Trend {
    if !(2..=3).contains(&points.len())
        || points.iter().any(|&(_, v)| !v.is_finite() || v < 0.)
        || points.windows(2).any(|p| p[0].0 >= p[1].0)
    {
        return Trend::Unstable;
    }
    let low = points.iter().map(|v| v.1).fold(f64::INFINITY, f64::min);
    let high = points.iter().map(|v| v.1).fold(f64::NEG_INFINITY, f64::max);
    let tolerance = 0.1;
    if high - low <= tolerance + 4. * f64::EPSILON * high.max(1.) {
        return Trend::Stable;
    }
    let [a, b, c] = points else {
        return Trend::Unstable;
    };
    let Some(duration) = c.0.checked_sub(a.0) else {
        return Trend::Unstable;
    };
    let Some(mid) = b.0.checked_sub(a.0) else {
        return Trend::Unstable;
    };
    let slope = (c.1 - a.1) / duration as f64;
    let error = (b.1 - (a.1 + slope * mid as f64)).abs();
    if !slope.is_finite()
        || !error.is_finite()
        || error > tolerance + 4. * f64::EPSILON * high.max(1.)
    {
        Trend::Unstable
    } else {
        Trend::Linear {
            ppm: slope * 1e6,
            middle_error_samples: error,
        }
    }
}

#[path = "measure_probe_clock_tone_fit.rs"]
pub mod tone;
