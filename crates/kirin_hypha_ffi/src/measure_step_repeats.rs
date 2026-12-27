//! Measure time-domain overshoot and settling only when the actual
//! baseline and plateau can be independently observed for each repeat.
use super::{double, time, VerifiedTake};
use std::ops::Range;
pub struct StepRepeats {
    pub(crate) waveform: Option<Box<[[f64; 6]; 32]>>,
    pub(crate) percent: [f64; 3],
    pub(crate) milliseconds: Option<[f64; 3]>,
}
/// Three takes of one step: the percentages, or why there are none.
pub(super) enum StepOutcome {
    Read(StepRepeats),
    /// The final change is too small to be the denominator of a percentage.
    FinalNearZero,
}

pub(super) fn observe(takes: &[VerifiedTake], rate: u32) -> Option<StepOutcome> {
    let pre = takes.first()?.source();
    if takes.len() != 3 || pre.len() != rate as usize || rate < 8000 {
        return None;
    }
    let edge = pre.len() / 2;
    let window = usize::try_from(rate.div_ceil(20)).ok()?; // 50 ms
    let hold = usize::try_from(rate.div_ceil(100)).ok()?; // last 10 ms minimum
    if pre[..edge].iter().any(|&x| x != 0.)
        || pre[edge..].iter().any(|&v| v != pre[edge])
        || (f64::from(pre[edge]) - 10_f64.powf(-12. / 20.)).abs() > 5e-8
    {
        return None;
    }
    let mut percent = [0.; 3];
    let mut milliseconds = Some([0.; 3]);
    for (i, t) in takes.iter().enumerate() {
        if t.source() != pre || t.post.len() != pre.len() || !t.live() {
            return None;
        }
        let before = t.post.get(edge.checked_sub(window)?..edge)?;
        let after = t.post.get(pre.len().checked_sub(window)?..)?;
        let trace = double(t.post.get(edge..)?);
        let measurement = match step_response(&double(before), &double(after), trace, rate) {
            Some(Ok(read)) => read,
            Some(Err(FinalNearZero)) => return Some(StepOutcome::FinalNearZero),
            None => return None,
        };
        if !measurement.overshoot_percent.is_finite() || measurement.overshoot_percent < 0. {
            return None;
        }
        percent[i] = measurement.overshoot_percent;
        match measurement.settling_seconds {
            Some(s) if s.is_finite() && s >= 0. => {
                if let Some(v) = milliseconds.as_mut() {
                    v[i] = s * 1000.;
                }
            }
            _ => milliseconds = None,
        }
    }
    percent.sort_by(f64::total_cmp);
    if let Some(v) = milliseconds.as_mut() {
        v.sort_by(f64::total_cmp);
    }
    Some(StepOutcome::Read(StepRepeats {
        percent,
        milliseconds,
        waveform: observed_wave(&takes[2], rate, edge, None, hold),
    }))
}

// Use only the observed envelope of a verified 10-cycle response, not the
// foreground sine itself. Quiet padding belongs to the same aligned take.
pub(super) fn burst(takes: &[VerifiedTake], rate: u32) -> Option<StepRepeats> {
    use kirin_measure::measure_purpose_plan::burst::TimeBurstPlan;
    let quiet = std::num::NonZeroU32::new(rate / 10)?;
    let plan = TimeBurstPlan::prepare(rate, -12., -12., quiet, quiet).ok()?;
    let reference = plan.render_offline();
    let w = plan.windows();
    let edge = w.tone_body.start as usize;
    let end = w.plateau.end as usize;
    let hold = rate.div_ceil(1000) as usize;
    let base = (edge / 2)..(edge - edge / 4);
    let last = (end.checked_sub(3 * hold)?)..(end.checked_sub(hold)?);
    if takes.len() != 3 || last.start < w.plateau.start as usize {
        return None;
    }
    // The envelope of this short burst ripples by itself (about 0.1 dB). Only
    // what the chain adds to the stimulus is judged.
    let written = time::impulse_response(&reference, f64::from(rate), hold)
        .ok()?
        .envelope;
    let flat = w.plateau.start as usize..end;
    let mut percent = [0.; 3];
    let mut times = Some([0.; 3]);
    for (i, t) in takes.iter().enumerate() {
        if !t.live()
            || t.source().len() != reference.len()
            || t.post.len() != reference.len()
            || t.source()
                .iter()
                .zip(reference.iter())
                .any(|(&a, &b)| a.to_bits() != (b as f32).to_bits())
        {
            return None;
        }
        let obs = burst_response(
            &double(&t.post),
            &written,
            rate,
            base.clone(),
            last.clone(),
            flat.clone(),
            edge..end,
        )?;
        if !obs.overshoot_percent.is_finite() {
            return None;
        }
        percent[i] = obs.overshoot_percent;
        match obs.settling_seconds {
            Some(s) if s.is_finite() && s >= 0. => {
                if let Some(v) = times.as_mut() {
                    v[i] = s * 1000.;
                }
            }
            _ => times = None,
        }
    }
    percent.sort_by(f64::total_cmp);
    if let Some(v) = times.as_mut() {
        v.sort_by(f64::total_cmp);
    }
    Some(StepRepeats {
        percent,
        milliseconds: times,
        waveform: observed_wave(&takes[2], rate, edge, Some(w.tone_body.end as usize), hold),
    })
}

struct FinalNearZero;

/// One step from the 50 ms before it, the last 50 ms and everything after it.
/// Steady noise of the chain is not taken for movement of either level.
fn step_response(
    before: &[f64],
    after: &[f64],
    mut trace: Vec<f64>,
    rate: u32,
) -> Option<Result<time::StepResponse, FinalNearZero>> {
    let noise = deviation(before);
    let level = |x: &[f64]| {
        let mean = x.iter().sum::<f64>() / x.len() as f64;
        // Settled, not a peak or the end of a ramp.
        x.iter()
            .all(|&v| (v - mean).abs() <= 1e-6 + mean.abs() * 0.005 + 5. * noise)
            .then_some(mean)
    };
    let (baseline, target) = (level(before)?, level(after)?);
    if !time::step_change_resolved(before, after) {
        return Some(Err(FinalNearZero));
    }
    quiet_band(&mut trace, target, noise);
    let hold = rate.div_ceil(100) as usize; // last 10 ms minimum
    time::step_or_burst_response(&trace, f64::from(rate), baseline, target, hold)
        .ok()
        .map(Ok)
}

/// The noise a silent stretch shows: values within five times it of the final
/// level cannot be told from that level.
fn quiet_band(trace: &mut [f64], target: f64, noise: f64) {
    for v in trace {
        if (*v - target).abs() <= 5. * noise {
            *v = target;
        }
    }
}
fn deviation(x: &[f64]) -> f64 {
    let n = x.len().max(1) as f64;
    let mean = x.iter().sum::<f64>() / n;
    (x.iter().map(|v| (v - mean).powi(2)).sum::<f64>() / n).sqrt()
}

/// One burst: the returned envelope less the stimulus envelope's own ripple.
fn burst_response(
    post: &[f64],
    written: &[f64],
    rate: u32,
    base: Range<usize>,
    last: Range<usize>,
    flat: Range<usize>,
    judged: Range<usize>,
) -> Option<time::StepResponse> {
    let fs = f64::from(rate);
    let hold = rate.div_ceil(1000) as usize;
    let mut y = time::impulse_response(post, fs, hold).ok()?.envelope;
    let mean = |v: &[f64]| v.iter().sum::<f64>() / v.len() as f64;
    let baseline = mean(y.get(base.clone())?);
    let target = mean(y.get(last.clone())?);
    let commanded = mean(written.get(last.clone())?);
    if !target.is_finite() || commanded <= 0. || target <= 10. * baseline {
        return None;
    }
    let gain = target / commanded;
    for (n, (v, &w)) in y.iter_mut().zip(written).enumerate() {
        let ripple = w - commanded;
        *v -= gain
            * if flat.contains(&n) {
                ripple
            } else {
                ripple.max(0.)
            };
    }
    // A silent stretch of noise shows an envelope averaging 1.25 times its rms.
    let noise = baseline / 1.2533;
    let allowed = (target * (10_f64.powf(0.1 / 20.) - 1.)).max(5. * noise);
    if y.get(last)?.iter().any(|&v| (v - target).abs() > allowed) {
        return None;
    }
    quiet_band(&mut y, target, noise);
    time::step_or_burst_response(y.get(judged)?, fs, baseline, target, hold).ok()
}

// Native sample positions only, not a reconstruction or a source for
// overshoot/settling. Source and return have the same trial id. Position
// zero is the start of the body (i.e. after the sync, before quiet padding).
fn observed_wave(
    t: &VerifiedTake,
    rate: u32,
    edge: usize,
    burst_end: Option<usize>,
    hold: usize,
) -> Option<Box<[[f64; 6]; 32]>> {
    let fs = f64::from(rate);
    let lag = t.pilot.lag_samples();
    let pre = t.source();
    if !t.live()
        || t.plan.channel != 0
        || !lag.is_finite()
        || (lag - lag.round()).abs() > 0.01
        || pre.len() != t.post.len()
    {
        return None;
    }
    let mut samples = [0usize; 32];
    let env = if let Some(stop) = burst_end {
        // One pair of opposite peaks and a zero-crossing per commanded
        // period. Read the actual nearest samples, not a sine template.
        let length = stop.checked_sub(edge)?;
        if length.checked_mul(100)? != rate as usize {
            return None;
        }
        samples[0] = edge.checked_sub(hold)?;
        for (i, x) in samples[1..31].iter_mut().enumerate() {
            let quarter = i / 3 * 4 + [0, 1, 3][i % 3];
            *x = edge + (quarter * length + 20) / 40;
        }
        samples[31] = stop.checked_add(hold)?;
        let before = time::impulse_response(&double(pre), fs, hold)
            .ok()?
            .envelope;
        let after = time::impulse_response(&double(&t.post), fs, hold)
            .ok()?
            .envelope;
        Some((before, after))
    } else {
        let last = pre.len().checked_sub(edge + 1)?;
        samples[..4].copy_from_slice(&[
            edge.checked_sub(hold)?,
            edge.checked_sub(rate.div_ceil(1000) as usize)?,
            edge.checked_sub(1)?,
            edge,
        ]);
        // Dense through the transition, then spread into the plateau.
        for (i, x) in samples[4..].iter_mut().enumerate() {
            *x = edge + i + ((last.checked_sub(27)? as f64).powf(i as f64 / 27.)).round() as usize;
        }
        None
    };
    if samples.windows(2).any(|w| w[0] >= w[1]) {
        return None;
    }
    let mut trace = Box::new([[0.; 6]; 32]);
    for (row, k) in trace.iter_mut().zip(samples) {
        row[0] = 1.;
        row[1] = k as f64 * 1000. / fs;
        row[2] = f64::from(*pre.get(k)?);
        row[3] = f64::from(*t.post.get(k)?);
        if let Some((before, after)) = &env {
            row[4] = *before.get(k)?;
            row[5] = *after.get(k)?;
            row[0] = 3.;
        }
        if row.iter().any(|x| !x.is_finite()) {
            return None;
        }
    }
    t.live().then_some(trace)
}

#[cfg(test)]
#[path = "measure_step_repeats_tests.rs"]
mod tests;
