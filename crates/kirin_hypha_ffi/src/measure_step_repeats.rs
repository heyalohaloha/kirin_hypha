//! Measure time-domain overshoot and settling only when the actual
//! baseline and plateau can be independently observed for each repeat.
use super::{average, double, time, VerifiedTake};
pub struct StepRepeats {
    pub(crate) waveform: Option<Box<[[f64; 6]; 32]>>,
    pub(crate) percent: [f64; 3],
    pub(crate) milliseconds: Option<[f64; 3]>,
}
pub(super) fn observe(takes: &[VerifiedTake], rate: u32) -> Option<StepRepeats> {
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
        let baseline = average(t.post.get(edge.checked_sub(window)?..edge)?)?;
        let target = average(t.post.get(pre.len().checked_sub(window)?..)?)?;
        let trace = double(t.post.get(edge..)?);
        let measurement =
            time::step_or_burst_response(&trace, f64::from(rate), baseline, target, hold).ok()?;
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
    Some(StepRepeats {
        percent,
        milliseconds,
        waveform: observed_wave(&takes[2], rate, edge, None, hold),
    })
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
        let post = double(&t.post);
        let fs = f64::from(rate);
        let y = time::impulse_response(&post, fs, hold).ok()?.envelope;
        let baseline = y.get(base.clone())?.iter().sum::<f64>() / base.len() as f64;
        let plateau = y.get(last.clone())?;
        let target = plateau.iter().sum::<f64>() / plateau.len() as f64;
        if !target.is_finite()
            || target <= 10. * baseline
            || plateau
                .iter()
                .any(|&v| (20. * (v / target).log10()).abs() > 0.1)
        {
            return None;
        }
        let obs =
            time::step_or_burst_response(y.get(edge..end)?, fs, baseline, target, hold).ok()?;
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
    // VerifiedTake already compensated the integer floor of the pilot lag.
    let shift = (lag.round() - lag.floor()) as usize;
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
        let last = pre.len().checked_sub(edge + shift + 1)?;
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
        row[3] = f64::from(*t.post.get(k + shift)?);
        if let Some((before, after)) = &env {
            row[4] = *before.get(k)?;
            row[5] = *after.get(k + shift)?;
            row[0] = 3.;
        }
        if row.iter().any(|x| !x.is_finite()) {
            return None;
        }
    }
    t.live().then_some(trace)
}
