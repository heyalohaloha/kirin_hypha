//! Three independent physical returns, paired with their written carrier.
//! Report no timing for a stationary, truncated, unqualified or recrossing
//! envelope. No extrapolation before the first complete carrier observation.
use super::{dynamics, stable_gain, transition, VerifiedTake};
use kirin_measure::measure_purpose_plan::time::DynamicsTimingPlan;
use std::num::NonZeroU8;

fn window(pcm: &[f32], period: usize) -> Option<Vec<f64>> {
    if pcm.len() < period || period == 0 {
        return None;
    }
    let mut squared = pcm[..period]
        .iter()
        .map(|&x| f64::from(x).powi(2))
        .sum::<f64>();
    let mut out = Vec::with_capacity(pcm.len() + 1 - period);
    for k in 0..=pcm.len() - period {
        if k > 0 {
            squared += f64::from(pcm[k + period - 1]).powi(2) - f64::from(pcm[k - 1]).powi(2);
        }
        if !squared.is_finite() || squared <= 0. {
            return None;
        }
        out.push((squared / period as f64).sqrt());
    }
    Some(out)
}
fn timings(t: &VerifiedTake, rate: u32, at: usize) -> Option<[f64; 2]> {
    let section = 2 * rate as usize;
    // Choose an exact whole number of carrier cycles. The observation
    // stride remains one sample. A 10ms aperture cannot certify a fast
    // transition at a non-integral frames-per-cycle rate.
    let period = aperture(rate)?;
    let initial = stable_gain(t, at.checked_sub(section)?..at, rate / 100, -100.)?;
    let settled = stable_gain(t, at..at + section, rate / 100, -100.)?;
    if !initial.is_finite()
        || !settled.is_finite()
        || initial <= 0.
        || settled <= 0.
        || (20. * (settled / initial).log10()).abs() <= 0.05
    {
        return None;
    }
    let a = window(t.source().get(at..at + section)?, period)?;
    let b = window(t.post.get(at..at + section)?, period)?;
    let envelope = a
        .iter()
        .zip(&b)
        .map(|(x, y)| (y / x) as f32)
        .collect::<Vec<_>>();
    let limits =
        dynamics::measure_gain_step_timing(&envelope, initial as f32, settled as f32, 1, rate)?;
    let crossing = limits.from_step_to_63_percent?;
    let spread = limits.transition_10_to_90_percent;
    if spread.lower_ms <= 0. {
        return None;
    }
    let fit = transition::gain_transition(&a, &b, 1. / f64::from(rate), initial, settled).ok()?;
    let t63 = fit.seconds_to_63_percent? * 1000.;
    let t90 = fit.seconds_10_to_90? * 1000.;
    if !t63.is_finite()
        || !t90.is_finite()
        || !(crossing.lower_ms..=crossing.upper_ms).contains(&t63)
        || !(spread.lower_ms..=spread.upper_ms).contains(&t90)
    {
        return None;
    }
    let center =
        ((period - 1) as f64 * 0.5 - t.pilot.lag_samples().fract()) * 1000. / f64::from(rate);
    // Suppress aperture-limited estimates, not an infinitesimal transition.
    if t63 < center || t90 <= 2. * center {
        return None;
    }
    Some([t63 + center, t90])
}
fn aperture(rate: u32) -> Option<usize> {
    (1..=10).find_map(|cycles| {
        let samples = rate.checked_mul(cycles)?;
        (samples % 1000 == 0 && samples >= 1000).then_some((samples / 1000) as usize)
    })
}

pub struct ObservedTiming {
    pub crossings: [[f64; 4]; 3],
    pub rms: Option<Box<[[f64; 4]; 32]>>,
}

// Only the last verified receipt, the same one named in the result. Keep
// 32 actual windows (not interpolated points) in time order. An unresolved
// fractional offset suppresses the trace, not valid scalar measurements.
fn rms_trace(t: &VerifiedTake, rate: u32) -> Option<Box<[[f64; 4]; 32]>> {
    let period = aperture(rate)?;
    let section = 2 * rate as usize;
    let lag = t.pilot.lag_samples();
    if !t.live()
        || t.plan.channel != 0
        || !lag.is_finite()
        || (lag - lag.round()).abs() > 0.01
        || t.source().len() != 3 * section
        || t.post.len() != t.source().len()
    {
        return None;
    }
    // VerifiedTake already removed floor(lag). For a lag within 0.01 of
    // the next sample, use that observed sample; never extrapolate the tail.
    let shift = (lag.round() - lag.floor()) as usize;
    let last = section.checked_sub(period + shift)?;
    let mut trace = Box::new([[0.; 4]; 32]);
    let mut first = None;
    for (i, row) in trace.iter_mut().enumerate() {
        let k = match i {
            0 => 0,
            1 => last,
            _ => {
                let step = (i - 2) / 15 + 1;
                let j = ((i - 2) % 15) as f64 / 14.;
                let offset = period as f64 * ((1. + last as f64 / period as f64).powf(j) - 1.);
                step * section + (offset.round() as usize).min(last)
            }
        };
        if first.is_some_and(|x| x >= k) {
            return None;
        }
        first = Some(k);
        row[1] = (k as f64 + (period - 1) as f64 * 0.5) * 1000. / f64::from(rate);
        let level = |x: &[f32]| {
            let power = x.iter().map(|&v| f64::from(v).powi(2)).sum::<f64>() / x.len() as f64;
            (power.is_finite() && power > 0.).then(|| 10. * power.log10())
        };
        if let (Some(pre), Some(post)) = (
            level(t.source().get(k..k + period)?),
            level(t.post.get(k + shift..k + shift + period)?),
        ) {
            row[0] = 1.;
            row[2] = pre;
            row[3] = post;
        }
    }
    Some(trace)
}
pub(super) fn observe(takes: &[VerifiedTake], rate: u32) -> Option<ObservedTiming> {
    if takes.len() != 3 || !rate.is_multiple_of(100) {
        return None;
    }
    let stimulus =
        DynamicsTimingPlan::prepare(rate, 1000, [-30., -6.], -6., NonZeroU8::new(3)?).ok()?;
    let source = stimulus.render_offline().ok()?;
    let cut = stimulus.body_windows();
    let mut points = [[0.; 4]; 3];
    for (k, t) in takes.iter().enumerate() {
        if t.source() != source.samples() || t.post.len() != t.source().len() || !t.live() {
            return None;
        }
        super::quiet_reference(t, rate)?;
        let [a, b] = timings(t, rate, cut.attack_and_high.start as usize)?;
        let [c, d] = timings(t, rate, cut.release_and_final_low.start as usize)?;
        points[k] = [a, b, c, d];
    }
    Some(ObservedTiming {
        crossings: points,
        rms: rms_trace(&takes[2], rate),
    })
}
