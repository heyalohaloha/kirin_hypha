//! Hardware dBu values may only be presented from an identified calibration.
use super::{Metric, Plan};

pub(super) fn valid_hardware_units(metric: &Metric, plan: &Plan) -> bool {
    if !metric.unit.trim().eq_ignore_ascii_case("dBu") {
        return true;
    }
    if plan
        .calibration_id
        .as_deref()
        .is_some_and(|id| crate::path_identity::is_path_safe_component(id))
    {
        return true;
    }
    // UNCALIBRATED and other placeholder states can still carry the unit
    // and the requested grid, but never an apparent absolute level.
    metric.value.is_none()
        && metric.spread.is_none()
        && metric.evidence.is_none()
        && metric.curve.iter().all(|point| {
            point.value.is_none() && point.spread.is_none() && point.evidence.is_none()
        })
}
