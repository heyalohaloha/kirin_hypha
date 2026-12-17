//! U25/U35: gain transition timings and per-direction level slopes.
//! Consumers supply aligned envelopes and independently settled endpoints.
use super::harmonics::InvalidCapture;

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct TimingFit {
    pub tau_seconds: f64,
    pub r_squared: f64,
}
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct GainTransition {
    pub seconds_to_63_percent: Option<f64>,
    pub seconds_10_to_90: Option<f64>,
    pub timing_fit: Option<TimingFit>,
}

/// Aligned, nonnegative PRE/POST envelopes sampled at uniform interval.
/// Endpoint gains are linear POST/PRE ratios from settled sections, not peaks.
/// No fit is reported for a trace that does not resolve 10–90% of the change.
pub fn gain_transition(
    pre: &[f64],
    post: &[f64],
    interval: f64,
    initial_gain: f64,
    final_gain: f64,
) -> Result<GainTransition, InvalidCapture> {
    if pre.len() != post.len()
        || !(3..=1_048_576).contains(&pre.len())
        || !interval.is_finite()
        || !(1e-7..=1.0).contains(&interval)
    {
        return Err(InvalidCapture::Shape);
    }
    let delta = final_gain - initial_gain;
    if [initial_gain, final_gain]
        .iter()
        .any(|x| !x.is_finite() || *x < 0.0 || *x > 1e8)
        || delta.abs() < 1e-8
    {
        return Err(InvalidCapture::Shape);
    }
    let mut gain_progress = Vec::with_capacity(pre.len());
    for (&a, &b) in pre.iter().zip(post) {
        if !a.is_finite() || !b.is_finite() || a <= 1e-8 || b < 0.0 || a > 1e8 || b > 1e8 {
            return Err(InvalidCapture::IncoherentPre);
        }
        gain_progress.push((b / a - initial_gain) / delta);
    }
    let crossing = |level| {
        if gain_progress[0] >= level {
            return None;
        } // already in progress
        gain_progress
            .windows(2)
            .enumerate()
            .find(|(_, p)| p[0] < level && p[1] >= level)
            .map(|(i, p)| (i as f64 + (level - p[0]) / (p[1] - p[0])) * interval)
    };
    let seconds_to_63_percent = crossing(0.63);
    let t10_t90 = crossing(0.1).zip(crossing(0.9)).filter(|(a, b)| b > a);
    let timing_fit = t10_t90.and_then(|(a, b)| {
        let points: Vec<_> = gain_progress
            .iter()
            .enumerate()
            .filter_map(|(i, &p)| {
                let t = i as f64 * interval;
                (t >= a && t <= b && (0.1..=0.9).contains(&p)).then(|| (t, (-p).ln_1p()))
            })
            .collect();
        if points.len() < 4 {
            return None;
        }
        let n = points.len() as f64;
        let tx = points.iter().map(|x| x.0).sum::<f64>() / n;
        let ty = points.iter().map(|x| x.1).sum::<f64>() / n;
        let (xx, yy, xy) = points
            .iter()
            .fold((0.0, 0.0, 0.0), |(xx, yy, xy), &(x, y)| {
                let (dx, dy) = (x - tx, y - ty);
                (xx + dx * dx, yy + dy * dy, xy + dx * dy)
            });
        if xx <= 0.0 || yy <= 0.0 || xy >= 0.0 {
            return None;
        }
        let r_squared = (xy * xy / (xx * yy)).min(1.0);
        let tau_seconds = -xx / xy;
        (r_squared >= 0.95 && tau_seconds.is_finite()).then_some(TimingFit {
            tau_seconds,
            r_squared,
        })
    });
    Ok(GainTransition {
        seconds_to_63_percent,
        seconds_10_to_90: t10_t90.map(|(a, b)| b - a),
        timing_fit,
    })
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct SlopeSegment {
    pub from_input_db: f64,
    pub to_input_db: f64,
    pub output_db_per_input_db: f64,
}
/// Compute adjacent static slopes. The acquisition's Up/Down traces are
/// passed separately, preserving order and not averaging away hysteresis.
pub fn directional_slopes(points: &[(f64, f64)], upward: bool) -> Option<Vec<SlopeSegment>> {
    if points.len() < 2
        || points
            .iter()
            .any(|&(x, y)| !x.is_finite() || !y.is_finite())
    {
        return None;
    }
    points
        .windows(2)
        .map(|w| {
            let (a, x) = w[0];
            let (b, y) = w[1];
            let width = b - a;
            if width.abs() < 1e-9 || (width > 0.0) != upward {
                return None;
            }
            let slope = (y - x) / width;
            slope.is_finite().then_some(SlopeSegment {
                from_input_db: a,
                to_input_db: b,
                output_db_per_input_db: slope,
            })
        })
        .collect()
}

#[cfg(test)]
mod tests {
    use super::*;
    fn verify(tau: f64, from: f64, to: f64) {
        let dt = 0.0001;
        let count = (7.0 * tau / dt) as usize;
        let pre = vec![0.5; count];
        let post: Vec<_> = (0..count)
            .map(|i| 0.5 * (to + (from - to) * (-(i as f64) * dt / tau).exp()))
            .collect();
        let m = gain_transition(&pre, &post, dt, from, to).unwrap();
        assert!((m.seconds_to_63_percent.unwrap() - tau).abs() < 0.1 * tau);
        assert!((m.seconds_10_to_90.unwrap() - 9_f64.ln() * tau).abs() < 0.1 * tau);
        assert!((m.timing_fit.unwrap().tau_seconds - tau).abs() < 1e-6);
    }
    #[test]
    fn compressor_five_millisecond_attack_and_100_millisecond_release() {
        verify(0.005, 1.0, 0.25);
        verify(0.1, 0.25, 1.0);
    }
    #[test]
    fn truncated_capture_does_not_fabricate_timing_and_directions_stay_separate() {
        let before = [1.0; 8];
        let after = [1.0; 8];
        let m = gain_transition(&before, &after, 0.001, 1.0, 0.25).unwrap();
        assert_eq!(m.seconds_to_63_percent, None);
        assert_eq!(m.timing_fit, None);
        let up = directional_slopes(&[(-30.0, -30.0), (-20.0, -25.0)], true).unwrap();
        let down = directional_slopes(&[(-20.0, -22.0), (-30.0, -30.0)], false).unwrap();
        assert_eq!(up[0].output_db_per_input_db, 0.5);
        assert_eq!(down[0].output_db_per_input_db, 0.8);
        assert!(directional_slopes(&[(-30.0, -30.0), (-20.0, -25.0)], false).is_none());
    }
}
