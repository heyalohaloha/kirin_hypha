//! Existing accepted synthetic test programs, never program audio or a new take.
use super::{MetricPlan, Reading, VerifiedTake};
use kirin_measure::{
    measure_auto_inventory::session::bundle::file::{Bin, Curve},
    measure_presentation::MeasureState,
    measure_probe_response::log_sweep::Waterfall,
};

pub(crate) enum Preview {
    Empty,
    Wave(Vec<[f64; 3]>),
    Decay(Waterfall),
}
pub(super) fn waveform(
    metric: MetricPlan<'_>,
    r: &Reading,
    take: &VerifiedTake,
    rate: u32,
) -> Preview {
    let (MetricPlan::ToneGroup(false), Reading::ToneGroup(Some(reads))) = (metric, r) else {
        return Preview::Empty;
    };
    let Some(last) = reads.last().filter(|_| reads.len() == 3 && take.live()) else {
        return Preview::Empty;
    };
    let lag = take.pilot.lag_samples();
    if !lag.is_finite() || (lag - lag.round()).abs() > 0.01 {
        return Preview::Empty;
    }
    paired(take.source(), &take.post, rate, last.fundamental_hz)
        .map_or(Preview::Empty, Preview::Wave)
}
pub(crate) fn paired(pre: &[f32], post: &[f32], rate: u32, hz: f64) -> Option<Vec<[f64; 3]>> {
    if !(990. ..=1010.).contains(&hz) {
        return None;
    }
    let cycle = (f64::from(rate) / hz).ceil() as usize;
    if !(8..=384).contains(&cycle) || pre.len() != post.len() {
        return None;
    }
    let start = pre.len().checked_sub(cycle * 3)?;
    let count = cycle.min(256);
    let q = |v: f32| (f64::from(v) * 100_000.).round() / 100_000.;
    let x = (0..count)
        .map(|i| {
            let rel = i * cycle / count;
            let a = *pre.get(start + rel)?;
            let b = *post.get(start + rel)?;
            (a.is_finite() && b.is_finite()).then_some([rel as f64, q(a), q(b)])
        })
        .collect::<Option<Vec<_>>>()?;
    let nonzero = x.iter().any(|r| r[1].abs() >= 0.01);
    nonzero.then_some(x)
}

pub(crate) fn rows(p: Preview, kind: u32, ordinal: u32, plan: u64, take: u64) -> Vec<Curve> {
    let curve = |row, reference: &str, band: &str, unit: &str, axis, bins| Curve {
        row,
        ordinal,
        plan_id: plan,
        trial: take,
        reference: reference.into(),
        band: band.into(),
        unit: unit.into(),
        delta_unit: None,
        axis,
        basis: "aligned",
        bins,
    };
    let bin = |x, pre: Option<f64>, post: Option<f64>| Bin {
        x,
        pre: pre.filter(|_| post.is_some()),
        post,
        delta: None,
        low: None,
        high: None,
        state: if post.is_some() {
            MeasureState::Measured
        } else {
            MeasureState::NotMeasured
        },
        reason: if post.is_some() {
            String::new()
        } else {
            "Sweep band unobserved".into()
        },
    };
    match (p, kind) {
        (Preview::Wave(p), 27) => vec![curve(
            None,
            "PRE / POST",
            "WAVESHAPING 1 kHz",
            "FS",
            "sample",
            p.into_iter()
                .map(|[i, a, b]| bin(i, Some(a), Some(b)))
                .collect(),
        )],
        (Preview::Decay(p), 23) => p
            .into_iter()
            .map(|(t, row, direct)| {
                curve(
                    Some(t),
                    "POST",
                    if direct { "DIRECT SOUND" } else { "WATERFALL" },
                    "dB",
                    "Hz",
                    row.into_iter()
                        .map(|(hz, power)| bin(hz, None, power))
                        .collect(),
                )
            })
            .collect(),
        _ => vec![],
    }
}

#[cfg(test)]
#[path = "measure_auto_result_curves_tests.rs"]
mod tests;
