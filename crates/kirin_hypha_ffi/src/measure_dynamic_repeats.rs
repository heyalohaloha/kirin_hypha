//! Three independent physical returns, paired with their written carrier. Each
//! direction stands on its own: one that cannot be read does not erase the
//! other. No extrapolation before the first complete carrier observation.
use super::{compressor, stable_gain, VerifiedTake};
use kirin_measure::measure_probe_delay::split_lag;
use kirin_measure::measure_purpose_plan::time::DynamicsTimingPlan;
use std::num::NonZeroU8;

#[path = "measure_dynamic_envelope.rs"]
mod envelope;
use envelope::{aperture, Time};

/// Times, compressor-compatible shape, and whether gain fell.
type StepTiming = ([Time; 2], bool, bool);

fn timings(t: &VerifiedTake, rate: u32, at: usize) -> Option<StepTiming> {
    let section = 2 * rate as usize;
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
    let from = at.checked_sub(period)?;
    let a = envelope::amplitude(t.source().get(from..at + section)?, rate)?;
    let b = envelope::amplitude(t.post.get(from..at + section)?, rate)?;
    let trace = a
        .iter()
        .zip(&b)
        .map(|(x, y)| (y / x) as f32)
        .collect::<Vec<_>>();
    let lag = split_lag(t.pilot.lag_samples()).1;
    let read = envelope::times(&trace, initial, settled, rate, lag)?;
    let centre = ((period - 1) as f64 * 0.5 - lag) / f64::from(rate);
    let shape = !read[0].below
        && compressor::compatible_shape(
            trace.get(period..)?,
            initial,
            settled,
            read[0].first_ms / 1000. - centre,
            rate,
            f64::from(period as u32) / f64::from(rate),
        );
    Some((read, shape, settled < initial))
}

/// A compressor turns down when the input rises and back up when it falls.
pub(super) fn compressing(fell_on_rise: bool, fell_on_fall: bool) -> bool {
    fell_on_rise && !fell_on_fall
}

pub struct ObservedTiming {
    /// Per take: attack 63 %, attack 10-90 %, release 63 %, release 10-90 %,
    /// as first crossings and as last ones. Zero where a direction is missing.
    pub crossings: [[f64; 4]; 3],
    pub settled_by: [[f64; 4]; 3],
    /// Bit 0 attack, bit 1 release: not readable on all three takes.
    pub missing: u8,
    /// Bit n: metric n is only known to be no longer than its value.
    pub below: u8,
    /// Attack and release shape bits, or `NOT_COMPRESSING`.
    pub shape: u8,
    pub rms: Option<Box<[[f64; 4]; 32]>>,
}

// Only the last verified receipt, the same one named in the result. Record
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
    let last = section.checked_sub(period)?;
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
            level(t.post.get(k..k + period)?),
        ) {
            row[0] = 1.;
            row[2] = pre;
            row[3] = post;
        }
    }
    Some(trace)
}
/// A direction needs the same three takes; a missing value is not zero.
fn complete_direction<T>(steps: [Option<T>; 3]) -> Option<[T; 3]> {
    let [a, b, c] = steps;
    Some([a?, b?, c?])
}

/// How much the gain differs between the two levels on each side of the change
/// at `at`, read over the last 100 ms of each, where steady noise averages out.
/// `None` when either side is not steady enough to say.
fn level_change_db(pre: &[f32], post: &[f32], rate: u32, at: usize) -> Option<f64> {
    let window = rate as usize / 10;
    let gain = |end: usize| {
        let read = |from: usize, to: usize| {
            kirin_measure::measure_probe_response::static_gain(
                pre.get(from..to)?,
                post.get(from..to)?,
            )
            .ok()
            .map(|g| g.gain_db)
        };
        let middle = end.checked_sub(window / 2)?;
        let halves = [read(end.checked_sub(window)?, middle)?, read(middle, end)?];
        ((halves[0] - halves[1]).abs() <= 0.05).then_some(read(end - window, end)?)
    };
    Some(gain(at.checked_add(2 * rate as usize)?)? - gain(at)?)
}
/// The change on the rise, when neither the rise nor the fall changes the gain.
fn unchanged_db(pre: &[f32], post: &[f32], rate: u32, cuts: [usize; 2]) -> Option<f64> {
    let [rise, fall] = cuts.map(|at| level_change_db(pre, post, rate, at));
    let (rise, fall) = (rise?, fall?);
    (rise.abs() <= 0.05 && fall.abs() <= 0.05).then_some(rise)
}
fn stimulus(rate: u32) -> Option<(Vec<f32>, [usize; 2])> {
    let plan =
        DynamicsTimingPlan::prepare(rate, 1000, [-30., -6.], -6., NonZeroU8::new(3)?).ok()?;
    let cut = plan.body_windows();
    let cuts = [
        cut.attack_and_high.start as usize,
        cut.release_and_final_low.start as usize,
    ];
    Some((plan.render_offline().ok()?.samples().to_vec(), cuts))
}
/// Three takes whose gain does not move with the level: a measured answer, not
/// a missing transition. The change of each take, in dB.
pub(super) fn unchanged(takes: &[VerifiedTake], rate: u32) -> Option<[f64; 3]> {
    if takes.len() != 3 || !rate.is_multiple_of(100) {
        return None;
    }
    let (source, cuts) = stimulus(rate)?;
    let mut change = [0.; 3];
    for (value, t) in change.iter_mut().zip(takes) {
        if t.source() != source || t.post.len() != source.len() || !t.live() {
            return None;
        }
        *value = unchanged_db(&source, &t.post, rate, cuts)?;
    }
    Some(change)
}

/// The three takes' readings of both directions, in the saved order. None when
/// neither direction is readable.
fn combine(
    attack: Option<[StepTiming; 3]>,
    release: Option<[StepTiming; 3]>,
    rms: Option<Box<[[f64; 4]; 32]>>,
) -> Option<ObservedTiming> {
    if attack.is_none() && release.is_none() {
        return None;
    }
    let mut out = ObservedTiming {
        crossings: [[0.; 4]; 3],
        settled_by: [[0.; 4]; 3],
        missing: u8::from(attack.is_none()) | (u8::from(release.is_none()) << 1),
        below: 0,
        shape: 3,
        rms,
    };
    let mut below = [true; 4];
    // A compressor turns down on the rise and not on the fall. With one
    // direction unread only that much of it can be asked.
    let mut compressor = true;
    for k in 0..3 {
        let rise = attack.map(|a| a[k]);
        let fall = release.map(|r| r[k]);
        compressor &= match (rise, fall) {
            (Some(a), Some(r)) => compressing(a.2, r.2),
            (Some(a), None) => a.2,
            (None, Some(r)) => !r.2,
            (None, None) => false,
        };
        for (first, step) in [(0, rise), (2, fall)] {
            let bit = if first == 0 { 1 } else { 2 };
            let Some((read, shape, _)) = step else {
                out.shape &= !bit;
                continue;
            };
            if !shape {
                out.shape &= !bit;
            }
            for (j, time) in read.into_iter().enumerate() {
                out.crossings[k][first + j] = time.first_ms;
                out.settled_by[k][first + j] = time.last_ms;
                below[first + j] &= time.below;
            }
        }
    }
    for (i, all) in below.into_iter().enumerate() {
        if all && out.missing & (1 << (i / 2)) == 0 {
            out.below |= 1 << i;
        }
    }
    if !compressor {
        out.shape = compressor::NOT_COMPRESSING;
    }
    Some(out)
}

pub(super) fn observe(takes: &[VerifiedTake], rate: u32) -> Option<ObservedTiming> {
    if takes.len() != 3 || !rate.is_multiple_of(100) {
        return None;
    }
    let stimulus =
        DynamicsTimingPlan::prepare(rate, 1000, [-30., -6.], -6., NonZeroU8::new(3)?).ok()?;
    let source = stimulus.render_offline().ok()?;
    let cut = stimulus.body_windows();
    let mut attack_steps = [None; 3];
    let mut release_steps = [None; 3];
    for (k, t) in takes.iter().enumerate() {
        if t.source() != source.samples() || t.post.len() != t.source().len() || !t.live() {
            return None;
        }
        super::quiet_reference(t, rate)?;
        attack_steps[k] = timings(t, rate, cut.attack_and_high.start as usize);
        release_steps[k] = timings(t, rate, cut.release_and_final_low.start as usize);
    }
    combine(
        complete_direction(attack_steps),
        complete_direction(release_steps),
        rms_trace(&takes[2], rate),
    )
}

#[cfg(test)]
#[path = "measure_dynamic_repeats_direction_tests.rs"]
mod direction_tests;

#[cfg(test)]
#[path = "measure_dynamic_unchanged_tests.rs"]
mod unchanged_tests;
