//! §4-2 bridge: route validated cross-spectral support to the presentation.
//! Does not capture sound or estimate a spectrum; use only with response
//! items whose measurement rule explicitly requires coherence.
use super::{
    repeats::{prepare_repeat_point, RepeatError, RepeatObservation, RepeatPointScope},
    MeasureState,
};
use crate::measure_export::PlotPoint;

const COHERENCE_FLOOR: f64 = 0.9;

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct CrossSpectralEvidence {
    pub scope: RepeatPointScope,
    /// Exact capture epochs contributing to all four common-scale sums.
    pub capture_epochs: [u64; 3],
    pub pre_auto_sum: f64,
    pub post_auto_sum: f64,
    pub cross_real_sum: f64,
    pub cross_imag_sum: f64,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum CoherenceError {
    Repeats(RepeatError),
    UnrelatedEvidence,
    InvalidSpectrum,
}

fn coherence(evidence: CrossSpectralEvidence) -> Result<Option<f64>, CoherenceError> {
    let CrossSpectralEvidence {
        pre_auto_sum: pre,
        post_auto_sum: post,
        cross_real_sum: real,
        cross_imag_sum: imag,
        ..
    } = evidence;
    if ![pre, post, real, imag].into_iter().all(f64::is_finite) || pre < 0.0 || post < 0.0 {
        return Err(CoherenceError::InvalidSpectrum);
    }
    if pre == 0.0 || post == 0.0 {
        return if real == 0.0 && imag == 0.0 {
            Ok(None)
        } else {
            Err(CoherenceError::InvalidSpectrum)
        };
    }
    // Avoid forming Sxx*Syy, whose product can underflow even for valid sums.
    let scale = pre.max(post).sqrt();
    let cross = (real / scale).hypot(imag / scale);
    let normalized = cross / pre.min(post).sqrt();
    if !normalized.is_finite() || normalized > 1.0 + 16.0 * f64::EPSILON {
        return Err(CoherenceError::InvalidSpectrum);
    }
    Ok(Some(normalized.min(1.0).powi(2)))
}

pub fn prepare_coherent_response_point(
    observations: [RepeatObservation; 3],
    evidence: Option<CrossSpectralEvidence>,
) -> Result<PlotPoint, CoherenceError> {
    let point = prepare_repeat_point(observations).map_err(CoherenceError::Repeats)?;
    if matches!(
        point.state,
        MeasureState::OutOfRange | MeasureState::NotMeasured
    ) {
        return Ok(point);
    }
    let no_scalar = |state| PlotPoint {
        frequency_hz: point.frequency_hz,
        state,
        value: None,
        spread: None,
        evidence: None,
    };
    let Some(evidence) = evidence else {
        return Ok(no_scalar(MeasureState::NotMeasured));
    };
    let mut expected = observations.map(|take| take.capture_epoch);
    let mut received = evidence.capture_epochs;
    expected.sort_unstable();
    received.sort_unstable();
    if evidence.scope != observations[0].scope || expected != received {
        return Err(CoherenceError::UnrelatedEvidence);
    }
    match coherence(evidence)? {
        Some(gamma_squared) if gamma_squared >= COHERENCE_FLOOR => Ok(point),
        Some(_) => Ok(no_scalar(MeasureState::LowCoherence)),
        None => Ok(no_scalar(MeasureState::NotMeasured)),
    }
}

#[cfg(test)]
mod tests {
    use super::super::repeats::RepeatUnit;
    use super::*;

    fn takes() -> [RepeatObservation; 3] {
        std::array::from_fn(|i| RepeatObservation {
            scope: RepeatPointScope {
                comparison_epoch: 1,
                sample_rate_hz: 48_000,
                frequency_hz: 1000.0,
                unit: RepeatUnit::AmplitudeDb,
            },
            capture_epoch: i as u64 + 1,
            value: Some(-3.0),
        })
    }

    #[test]
    fn known_coherence_preserves_supported_curve_and_breaks_unstable_bin() {
        let observations = takes();
        let mut evidence = CrossSpectralEvidence {
            scope: observations[0].scope,
            capture_epochs: [3, 1, 2],
            pre_auto_sum: 3.0,
            post_auto_sum: 12.0,
            cross_real_sum: 6.0,
            cross_imag_sum: 0.0,
        };
        assert_eq!(coherence(evidence).unwrap(), Some(1.0));
        let valid = prepare_coherent_response_point(observations, Some(evidence)).unwrap();
        assert_eq!(valid.state, MeasureState::Measured);
        assert_eq!(valid.value, Some(-3.0));
        evidence.cross_real_sum = 2.0; // Known coherence 1/9.
        assert!((coherence(evidence).unwrap().unwrap() - 1.0 / 9.0).abs() < 1e-12);
        let low = prepare_coherent_response_point(observations, Some(evidence)).unwrap();
        assert_eq!(low.state, MeasureState::LowCoherence);
        assert_eq!((low.value, low.spread, low.evidence), (None, None, None));
    }

    #[test]
    fn absent_or_unrelated_spectrum_cannot_supply_confidence() {
        let observations = takes();
        assert_eq!(
            prepare_coherent_response_point(observations, None)
                .unwrap()
                .state,
            MeasureState::NotMeasured
        );
        let evidence = CrossSpectralEvidence {
            scope: observations[0].scope,
            capture_epochs: [1, 2, 3],
            pre_auto_sum: 1.0e-200,
            post_auto_sum: 1.0e-200,
            cross_real_sum: 1.0e-200,
            cross_imag_sum: 0.0,
        };
        assert!((coherence(evidence).unwrap().unwrap() - 1.0).abs() < 1e-12);
        assert_eq!(
            prepare_coherent_response_point(
                observations,
                Some(CrossSpectralEvidence {
                    capture_epochs: [1, 2, 2],
                    ..evidence
                })
            ),
            Err(CoherenceError::UnrelatedEvidence)
        );
        assert_eq!(
            prepare_coherent_response_point(
                observations,
                Some(CrossSpectralEvidence {
                    cross_real_sum: 2.0e-200,
                    ..evidence
                })
            ),
            Err(CoherenceError::InvalidSpectrum)
        );
        let silent = prepare_coherent_response_point(
            observations,
            Some(CrossSpectralEvidence {
                post_auto_sum: 0.0,
                cross_real_sum: 0.0,
                ..evidence
            }),
        )
        .unwrap();
        assert_eq!(silent.state, MeasureState::NotMeasured);
    }
}
