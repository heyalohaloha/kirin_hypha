//! Non-RT projection of one owner's qualified three-take response to a v1 metric.
use std::num::NonZeroU64;

use crate::measure_export::{Basis, Metric, PlotEvidence};
use crate::measure_presentation::MeasureState;
use crate::measure_probe_response::{
    present_qualified_added_gain, present_qualified_sweep_gain, PhaseBasis,
    QualifiedSweepObservation, ResponseError,
};
use crate::measure_result_owner::MeasureTicket;

/// Return no metric when no frequency yielded comparable data.
/// The response curve has no scalar until the plan defines a measured representative.
pub fn completed_response_metric(
    ticket: MeasureTicket,
    observed: [&QualifiedSweepObservation; 3],
    comparison_epoch: NonZeroU64,
) -> Result<Option<Metric>, ResponseError> {
    let curve = present_qualified_sweep_gain(ticket, observed, comparison_epoch)?;
    let has_measurement = curve.iter().any(|point| {
        point.value.is_some() || matches!(point.evidence, Some(PlotEvidence::Varying { .. }))
    });
    if !has_measurement {
        return Ok(None);
    }
    let basis = match observed[0].basis() {
        PhaseBasis::Raw => Basis::Raw,
        PhaseBasis::Aligned { delay_samples } => Basis::Aligned { delay_samples },
    };
    Ok(Some(Metric {
        id: "response".into(),
        unit: "dB".into(),
        value: None,
        basis,
        spread: None,
        state: MeasureState::NotMeasured,
        evidence: None,
        curve,
    }))
}

/// The added frequencies, as a metric of their own after the response, so the
/// response keeps its bytes. None where the rate has no added frequencies or
/// none of them yielded comparable data. The plan keeps its 31 frequencies.
pub fn completed_added_response_metric(
    ticket: MeasureTicket,
    observed: [&QualifiedSweepObservation; 3],
    comparison_epoch: NonZeroU64,
) -> Result<Option<Metric>, ResponseError> {
    let curve = present_qualified_added_gain(ticket, observed, comparison_epoch)?;
    if !curve.iter().any(|point| {
        point.value.is_some() || matches!(point.evidence, Some(PlotEvidence::Varying { .. }))
    }) {
        return Ok(None);
    }
    let basis = match observed[0].basis() {
        PhaseBasis::Raw => Basis::Raw,
        PhaseBasis::Aligned { delay_samples } => Basis::Aligned { delay_samples },
    };
    Ok(Some(Metric {
        id: "response_added".into(),
        unit: "dB".into(),
        value: None,
        basis,
        spread: None,
        state: MeasureState::NotMeasured,
        evidence: None,
        curve,
    }))
}
