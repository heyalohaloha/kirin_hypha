//! §4-2 presentation thresholds for a single observed comparison point.
//! Distinct from U06's stricter end-to-end reproducibility target and U28's
//! distinction between different preceding sounds.
use super::MeasureState;
use crate::measure_export::{PlotEvidence, PlotPoint};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum RepeatUnit {
    AmplitudeDb,
    /// Degrees on the same already-established phase basis/branch.
    PhaseDegrees,
    TimeSamples,
}

impl RepeatUnit {
    fn display_spread_limit(self) -> f64 {
        match self {
            Self::AmplitudeDb => 0.05,
            Self::PhaseDegrees => 0.5,
            Self::TimeSamples => 1.0,
        }
    }
}

// Allow only binary rounding around explicit thresholds, not measurement
// precision. A cap protects these rules from unphysical input magnitudes.
pub(crate) fn subtraction_roundoff(a: f64, b: f64, limit: f64) -> f64 {
    (2.0 * f64::EPSILON * a.abs().max(b.abs()).max(limit)).min(1e-10)
}

/// Validate explicit repeat spreads without inferring a spread where the
/// document does not contain one. Unknown units keep their own policies.
fn declared_spread_limit(id: &str, unit: &str, sample_rate_hz: u32) -> Option<f64> {
    match (id, unit.trim()) {
        (_, "dB" | "dBu" | "dBFS" | "dBTP") => Some(RepeatUnit::AmplitudeDb.display_spread_limit()),
        (_, "°" | "deg") => Some(RepeatUnit::PhaseDegrees.display_spread_limit()),
        (_, "sample" | "samples") => Some(RepeatUnit::TimeSamples.display_spread_limit()),
        ("phase", "rad") => Some(RepeatUnit::PhaseDegrees.display_spread_limit().to_radians()),
        ("group_delay", "s") => {
            Some(RepeatUnit::TimeSamples.display_spread_limit() / f64::from(sample_rate_hz))
        }
        ("group_delay", "ms") => Some(
            1_000.0 * RepeatUnit::TimeSamples.display_spread_limit() / f64::from(sample_rate_hz),
        ),
        _ => None,
    }
}

pub(crate) fn valid_metric_spreads(
    metric: &crate::measure_export::Metric,
    sample_rate_hz: u32,
) -> bool {
    if sample_rate_hz == 0 {
        return false;
    }
    let Some(limit) = declared_spread_limit(&metric.id, &metric.unit, sample_rate_hz) else {
        return true;
    };
    let accepted = |state, spread: Option<f64>| {
        state != MeasureState::Measured || spread.is_none_or(|reported| reported <= limit)
    };
    accepted(metric.state, metric.spread)
        && metric
            .curve
            .iter()
            .all(|point| accepted(point.state, point.spread))
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct RepeatPointScope {
    /// Owner-issued key for this exact plan, pair, calibration and basis.
    pub comparison_epoch: u64,
    pub sample_rate_hz: u32,
    pub frequency_hz: f64,
    pub unit: RepeatUnit,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct RepeatObservation {
    pub scope: RepeatPointScope,
    /// Owner-issued identifier of an independent captured take.
    pub capture_epoch: u64,
    pub value: Option<f64>,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum RepeatError {
    InvalidScope,
    IncomparableCapture,
    InvalidValue,
}

/// Only three distinct same-scope captures can give a definite point. An
/// incomplete capture preserves its empty position rather than a zero/dB value.
pub fn prepare_repeat_point(
    observations: [RepeatObservation; 3],
) -> Result<PlotPoint, RepeatError> {
    let [a, b, c] = observations;
    let scope = a.scope;
    if scope.comparison_epoch == 0
        || !(8_000..=384_000).contains(&scope.sample_rate_hz)
        || !scope.frequency_hz.is_finite()
        || scope.frequency_hz < 0.0
    {
        return Err(RepeatError::InvalidScope);
    }
    if observations
        .iter()
        .any(|take| take.scope != scope || take.capture_epoch == 0)
        || a.capture_epoch == b.capture_epoch
        || a.capture_epoch == c.capture_epoch
        || b.capture_epoch == c.capture_epoch
    {
        return Err(RepeatError::IncomparableCapture);
    }
    if observations
        .iter()
        .any(|take| take.value.is_some_and(|v| !v.is_finite()))
    {
        return Err(RepeatError::InvalidValue);
    }
    let empty = |state| PlotPoint {
        frequency_hz: scope.frequency_hz,
        value: None,
        spread: None,
        state,
        evidence: None,
    };
    if scope.frequency_hz > f64::from(scope.sample_rate_hz) / 2.0 {
        return Ok(empty(MeasureState::OutOfRange));
    }
    let [Some(x), Some(y), Some(z)] = observations.map(|take| take.value) else {
        return Ok(empty(MeasureState::NotMeasured));
    };
    let mut ordered = [x, y, z];
    ordered.sort_by(f64::total_cmp);
    let [min, middle, max] = ordered;
    let spread = max - min;
    if !spread.is_finite() {
        return Err(RepeatError::InvalidValue);
    }
    let limit = scope.unit.display_spread_limit();
    if spread <= limit + subtraction_roundoff(min, max, limit) {
        Ok(PlotPoint {
            value: Some(middle),
            // Only canonicalize the arithmetic overhang at the exact limit.
            // The stored evidence must pass the same existing v1 threshold.
            spread: Some(spread.min(limit)),
            ..empty(MeasureState::Measured)
        })
    } else {
        Ok(PlotPoint {
            spread: Some(spread),
            evidence: Some(PlotEvidence::Varying { min, max }),
            ..empty(MeasureState::Varying)
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn takes(unit: RepeatUnit, values: [Option<f64>; 3]) -> [RepeatObservation; 3] {
        std::array::from_fn(|i| RepeatObservation {
            scope: RepeatPointScope {
                comparison_epoch: 4,
                sample_rate_hz: 48_000,
                frequency_hz: 1000.0,
                unit,
            },
            capture_epoch: i as u64 + 9,
            value: values[i],
        })
    }

    #[test]
    fn published_boundary_keeps_the_exact_three_take_range_and_removes_the_line_when_varying() {
        for (unit, threshold) in [
            (RepeatUnit::AmplitudeDb, 0.05),
            (RepeatUnit::PhaseDegrees, 0.5),
            (RepeatUnit::TimeSamples, 1.0),
        ] {
            let measured = prepare_repeat_point(takes(
                unit,
                [Some(threshold), Some(0.0), Some(threshold / 2.0)],
            ))
            .unwrap();
            assert_eq!(measured.state, MeasureState::Measured);
            assert_eq!(measured.value, Some(threshold / 2.0));
            assert_eq!(measured.spread, Some(threshold));
            let varying = prepare_repeat_point(takes(
                unit,
                [Some(threshold * 2.0), Some(0.0), Some(threshold)],
            ))
            .unwrap();
            assert_eq!(varying.state, MeasureState::Varying);
            assert_eq!(varying.value, None);
            assert_eq!(
                varying.evidence,
                Some(PlotEvidence::Varying {
                    min: 0.0,
                    max: threshold * 2.0
                })
            );
        }
    }

    #[test]
    fn unavailable_values_or_reused_observations_are_not_confirmed_measurements() {
        let mut observations = takes(RepeatUnit::AmplitudeDb, [None, Some(0.0), Some(0.0)]);
        assert_eq!(
            prepare_repeat_point(observations).unwrap().state,
            MeasureState::NotMeasured
        );
        observations[0].capture_epoch = observations[1].capture_epoch;
        assert_eq!(
            prepare_repeat_point(observations),
            Err(RepeatError::IncomparableCapture)
        );
        let mut observations = takes(RepeatUnit::AmplitudeDb, [Some(0.0); 3]);
        observations[0].scope.comparison_epoch += 1;
        assert_eq!(
            prepare_repeat_point(observations),
            Err(RepeatError::IncomparableCapture)
        );
        let mut observations = takes(RepeatUnit::AmplitudeDb, [Some(0.0); 3]);
        observations
            .iter_mut()
            .for_each(|take| take.scope.frequency_hz = 24_001.0);
        let point = prepare_repeat_point(observations).unwrap();
        assert_eq!(point.state, MeasureState::OutOfRange);
        assert_eq!(point.value, None);
    }

    #[test]
    fn n1882_one_outlier_and_readback_are_not_symmetric_error_bars() {
        for (unit, limit) in [
            (RepeatUnit::AmplitudeDb, 0.05),
            (RepeatUnit::PhaseDegrees, 0.5),
            (RepeatUnit::TimeSamples, 1.0),
        ] {
            for delta in [0., limit / 100., limit, limit * 2.] {
                for at in 0..3 {
                    let mut obs = [Some(0.); 3];
                    obs[at] = Some(delta);
                    let row = prepare_repeat_point(takes(unit, obs)).unwrap();
                    if delta <= limit {
                        assert_eq!(row.state, MeasureState::Measured);
                        assert_eq!(row.value, Some(0.));
                        assert_eq!(row.spread, Some(delta));
                        assert_eq!(row.evidence, None);
                    } else {
                        assert_eq!(row.state, MeasureState::Varying);
                        assert_eq!(row.value, None);
                        assert_eq!(row.spread, Some(delta));
                        assert_eq!(
                            row.evidence,
                            Some(PlotEvidence::Varying {
                                min: 0.,
                                max: delta
                            })
                        );
                    }
                    let bytes = serde_json::to_vec(&row).unwrap();
                    let again: PlotPoint = serde_json::from_slice(&bytes).unwrap();
                    assert_eq!(row, again);
                }
            }
        }
    }
}
