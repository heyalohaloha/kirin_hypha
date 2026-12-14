//! Measure time-domain overshoot and settling only when the actual
//! baseline and plateau can be independently observed for each repeat.
use super::{average, double, time, VerifiedTake};
pub(crate) struct StepRepeats {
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
        let measurement = time::step_or_burst_response(&trace, f64::from(rate), baseline, target, hold).ok()?;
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
    Some(StepRepeats { percent, milliseconds })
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
            || plateau.iter().any(|&v| (20. * (v / target).log10()).abs() > 0.1)
        {
            return None;
        }
        let obs = time::step_or_burst_response(y.get(edge..end)?, fs, baseline, target, hold).ok()?;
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
    })
}
