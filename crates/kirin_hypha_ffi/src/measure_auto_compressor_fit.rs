//! Fit the observed steady transfer and qualify timing labels only; no capture or plan changes.
/// Timing shape of a chain that does not act as a compressor over the two steps.
pub(crate) const NOT_COMPRESSING: u8 = 8;

#[derive(Clone, Copy, Debug, Default)]
pub(crate) struct StaticEstimate {
    pub threshold: Option<f64>,
    pub ratio: Option<f64>,
    pub knee: Option<f64>,
}
/// The gain change per dB of input above threshold `t` with knee width `k`.
fn hinge(x: f64, t: f64, k: f64) -> f64 {
    let u = x - t;
    if u <= -k * 0.5 {
        0.
    } else if u >= k * 0.5 {
        u
    } else {
        (u + k * 0.5).powi(2) / (2. * k)
    }
}

const SLOPE_MIN: f64 = -0.98;
const SLOPE_MAX: f64 = -0.10;

fn sampled_shape(points: &[(f64, f64)], t: f64, k: f64) -> bool {
    let below = points.iter().filter(|p| p.0 <= t - k * 0.5).count();
    let above = points.iter().filter(|p| p.0 >= t + k * 0.5).count();
    below >= 2 && above >= 2
}

/// Feasible slopes after eliminating the free makeup gain. Pairwise
/// intersection is exact: the intercept intervals then share a common point.
fn ratios_within(points: &[(f64, f64)], t: f64, k: f64, limit: f64) -> Option<(f64, f64)> {
    if !sampled_shape(points, t, k) {
        return None;
    }
    let (mut low, mut high) = (SLOPE_MIN, SLOPE_MAX);
    for (i, &(x, g)) in points.iter().enumerate() {
        for &(y, q) in &points[i + 1..] {
            let dh = hinge(y, t, k) - hinge(x, t, k);
            if dh <= 0. {
                if (q - g).abs() > 2. * limit {
                    return None;
                }
            } else {
                low = low.max((q - g - 2. * limit) / dh);
                high = high.min((q - g + 2. * limit) / dh);
                if low > high {
                    return None;
                }
            }
        }
    }
    Some((1. / (1. + high), 1. / (1. + low)))
}

pub(crate) fn fit(points: &[(f64, f64)], step: f64) -> StaticEstimate {
    let missing = StaticEstimate::default();
    if points.len() < 8
        || !points.iter().all(|&(x, g)| x.is_finite() && g.is_finite())
        || !points.windows(2).all(|p| p[1].0 - p[0].0 >= step * 0.75)
        || points[0].1 - points[points.len() - 1].1 < 1.
    {
        return missing;
    }
    let x0 = points[0].0;
    let x1 = points[points.len() - 1].0;
    let n = points.len() as f64;
    let avg = points.iter().map(|p| p.1).sum::<f64>() / n;
    let mut best = None::<(f64, f64, f64, f64)>;
    let mut hard = f64::INFINITY;
    let mut threshold_span = (f64::INFINITY, f64::NEG_INFINITY);
    let mut ratio_span = (f64::INFINITY, f64::NEG_INFINITY);
    let mut knee_span = (f64::INFINITY, f64::NEG_INFINITY);
    let candidates = || {
        (0..=((x1 - x0) * 4.) as u16).flat_map(|i| {
            let t = x0 + f64::from(i) * 0.25;
            (0..=24).map(move |j| (t, f64::from(j) * 0.5))
        })
    };
    let evaluate = |t: f64, k: f64| {
        let hinge = |x: f64| hinge(x, t, k);
        if !sampled_shape(points, t, k) {
            return None;
        }
        let hbar = points.iter().map(|p| hinge(p.0)).sum::<f64>() / n;
        let (xy, xx) = points.iter().fold((0., 0.), |(xy, xx), &(x, gain)| {
            let h = hinge(x) - hbar;
            (xy + h * (gain - avg), xx + h * h)
        });
        let a = xy / xx;
        if !(SLOPE_MIN..=SLOPE_MAX).contains(&a) {
            return None;
        }
        let residual = points
            .iter()
            .map(|&(x, gain)| (gain - avg - a * (hinge(x) - hbar)).abs())
            .fold(0_f64, f64::max);
        Some((residual, 1. / (1. + a)))
    };
    for (t, k) in candidates() {
        if let Some((residual, ratio)) = evaluate(t, k) {
            if k == 0. {
                hard = hard.min(residual);
            }
            if best.is_none_or(|b| residual < b.0) {
                best = Some((residual, t, k, ratio));
            }
        }
    }
    let Some((residual, t, k, ratio)) = best.filter(|b| b.0 <= 0.12) else {
        return missing;
    };
    for (alt_t, alt_k) in candidates() {
        if let Some((least, most)) = ratios_within(points, alt_t, alt_k, residual + 0.04) {
            threshold_span.0 = threshold_span.0.min(alt_t);
            threshold_span.1 = threshold_span.1.max(alt_t);
            ratio_span.0 = ratio_span.0.min(least);
            ratio_span.1 = ratio_span.1.max(most);
            knee_span.0 = knee_span.0.min(alt_k);
            knee_span.1 = knee_span.1.max(alt_k);
        }
    }
    let ratio_deviation = (ratio - ratio_span.0).max(ratio_span.1 - ratio);
    if threshold_span.1 - threshold_span.0 > 2. || ratio_deviation > ratio * 0.10 {
        return missing;
    }
    // A hard-looking curve does not prove zero width. Two different sampled
    // interior levels and a worse hard-knee alternative are required.
    let interior = points
        .iter()
        .filter(|p| (p.0 - t).abs() < k * 0.5 - 1e-9)
        .count();
    StaticEstimate {
        threshold: Some(t),
        ratio: Some(ratio),
        knee: (interior >= 2
            && k >= step
            && hard > residual + 0.08
            && knee_span.1 - knee_span.0 <= 3.)
            .then_some(k),
    }
}

// A sampled exponential-like envelope may have more than one physical
// stage. This tests compatibility, not device topology or a knob value.
pub(crate) fn compatible_shape(
    envelope: &[f32],
    initial: f64,
    settled: f64,
    tau_s: f64,
    rate: u32,
    aperture_s: f64,
) -> bool {
    if tau_s < 4. * aperture_s || tau_s * 5. > envelope.len() as f64 / f64::from(rate) {
        return false;
    }
    [0.25, 0.5, 1.5, 2.5, 4.0].into_iter().all(|scale| {
        let i = (tau_s * scale * f64::from(rate)).round() as usize;
        let expected = 1. - (-scale).exp();
        envelope.get(i).is_some_and(|&x| {
            ((f64::from(x) - initial) / (settled - initial) - expected).abs() <= 0.06
        })
    })
}
#[cfg(test)]
#[path = "measure_auto_compressor_fit_tests.rs"]
mod tests;
