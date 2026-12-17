//! U30 offline interface-noise baseline; no sample I/O or analogue inference.
use super::HardwareContext;
use crate::measure_presentation::{repeats::subtraction_roundoff, MeasureState};

const FLOOR_GUARD_DB: f64 = 20.0;

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct NoiseWindow {
    pub context: HardwareContext,
    pub band_low_hz: f64,
    pub band_high_hz: f64,
    pub frames: u32,
    /// Identical window/weighting/channel policy at both capture sites.
    pub analysis_id: u64,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct NoiseCapture {
    pub window: NoiseWindow,
    pub capture_epoch: u64,
    /// Existing meter's settled, stimulus-free RMS. No input audio is held.
    pub rms_dbfs: f64,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct NoiseBaseline {
    pub calibration_id: u64,
    pub interface_only: [NoiseCapture; 3],
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum NoiseRelation {
    UnknownOrCorrelated,
    /// A supplied observation, not inferred from two RMS values.
    IndependentlyVerifiedIncoherent,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum HardwareNoiseError {
    InvalidCapture,
    Uncalibrated,
    ReusedCapture,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct CorrectedHardwareNoise {
    pub calibration_id: u64,
    pub combined_rms_dbfs: f64,
    pub interface_rms_dbfs: f64,
    pub excess_rms_dbfs: Option<f64>,
    pub state: MeasureState,
}

fn validate(captures: [NoiseCapture; 3]) -> Option<[f64; 3]> {
    let window = captures[0].window;
    let c = window.context;
    if !(8_000..=384_000).contains(&c.sample_rate_hz)
        || c.input_path_id == 0
        || c.output_path_id == 0
        || c.configuration_epoch == 0
        || window.analysis_id == 0
        || window.frames == 0
        || !window.band_low_hz.is_finite()
        || !window.band_high_hz.is_finite()
        || window.band_low_hz < 0.0
        || window.band_low_hz >= window.band_high_hz
        || window.band_high_hz > f64::from(c.sample_rate_hz) / 2.0
        || captures.iter().any(|item| {
            item.window != window
                || item.capture_epoch == 0
                || !(-300.0..0.0).contains(&item.rms_dbfs)
        })
        || captures[0].capture_epoch == captures[1].capture_epoch
        || captures[0].capture_epoch == captures[2].capture_epoch
        || captures[1].capture_epoch == captures[2].capture_epoch
    {
        return None;
    }
    let mut rms = captures.map(|item| item.rms_dbfs);
    rms.sort_by(f64::total_cmp);
    Some(rms)
}

pub fn subtract_interface_noise(
    observed: [NoiseCapture; 3],
    baseline: Option<NoiseBaseline>,
    relation: NoiseRelation,
) -> Result<CorrectedHardwareNoise, HardwareNoiseError> {
    let measured = validate(observed).ok_or(HardwareNoiseError::InvalidCapture)?;
    let baseline = baseline
        .filter(|b| b.calibration_id != 0)
        .ok_or(HardwareNoiseError::Uncalibrated)?;
    let reference = validate(baseline.interface_only).ok_or(HardwareNoiseError::Uncalibrated)?;
    if observed[0].window != baseline.interface_only[0].window {
        return Err(HardwareNoiseError::Uncalibrated);
    }
    if observed.iter().any(|take| {
        baseline
            .interface_only
            .iter()
            .any(|control| control.capture_epoch == take.capture_epoch)
    }) {
        return Err(HardwareNoiseError::ReusedCapture);
    }
    // Use the quietest total and loudest baseline to prove separation before
    // subtracting representative power. Keep both observed levels regardless.
    // Exact guard equality remains below floor. A tiny difference caused
    // only by the representation of the two dB readings proves nothing.
    let guard_roundoff = subtraction_roundoff(measured[0], reference[2], FLOOR_GUARD_DB);
    let (state, excess_rms_dbfs) = if measured[0] - reference[2] <= FLOOR_GUARD_DB + guard_roundoff
    {
        (MeasureState::BelowFloor, None)
    } else if relation != NoiseRelation::IndependentlyVerifiedIncoherent {
        (MeasureState::NotMeasured, None)
    } else {
        let measured_power = 10.0_f64.powf(measured[1] / 10.0);
        let reference_power = 10.0_f64.powf(reference[1] / 10.0);
        let excess = 10.0 * (measured_power - reference_power).log10();
        if !excess.is_finite() {
            return Err(HardwareNoiseError::InvalidCapture);
        }
        (MeasureState::Measured, Some(excess))
    };
    Ok(CorrectedHardwareNoise {
        calibration_id: baseline.calibration_id,
        combined_rms_dbfs: measured[1],
        interface_rms_dbfs: reference[1],
        excess_rms_dbfs,
        state,
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    fn fixture(first_epoch: u64, values: [f64; 3]) -> [NoiseCapture; 3] {
        std::array::from_fn(|i| NoiseCapture {
            window: NoiseWindow {
                context: HardwareContext {
                    sample_rate_hz: 48_000,
                    input_path_id: 1,
                    output_path_id: 2,
                    configuration_epoch: 3,
                },
                band_low_hz: 20.0,
                band_high_hz: 20_000.0,
                frames: 2048,
                analysis_id: 4,
            },
            capture_epoch: first_epoch + i as u64,
            rms_dbfs: values[i],
        })
    }

    #[test]
    fn subtracts_power_not_db_and_retains_raw_levels_and_calibration_id() {
        let combined = 10.0 * (1.0e-8_f64 + 1.0e-11).log10();
        let observed = fixture(11, [combined; 3]);
        let control = NoiseBaseline {
            calibration_id: 7,
            interface_only: fixture(1, [-110.0; 3]),
        };
        let result = subtract_interface_noise(
            observed,
            Some(control),
            NoiseRelation::IndependentlyVerifiedIncoherent,
        )
        .unwrap();
        assert_eq!(result.state, MeasureState::Measured);
        assert_eq!(result.calibration_id, 7);
        assert_eq!(result.combined_rms_dbfs, combined);
        assert_eq!(result.interface_rms_dbfs, -110.0);
        assert!((result.excess_rms_dbfs.unwrap() + 80.0).abs() < 0.02);
        let unproven =
            subtract_interface_noise(observed, Some(control), NoiseRelation::UnknownOrCorrelated)
                .unwrap();
        assert_eq!(unproven.state, MeasureState::NotMeasured);
        assert_eq!(unproven.excess_rms_dbfs, None);
    }

    #[test]
    fn lower_take_near_the_floor_mixed_window_and_reused_capture_are_not_evidence() {
        let observed = fixture(11, [-90.0, -80.0, -80.0]);
        let control = NoiseBaseline {
            calibration_id: 7,
            interface_only: fixture(1, [-110.0; 3]),
        };
        let answer = subtract_interface_noise(
            observed,
            Some(control),
            NoiseRelation::IndependentlyVerifiedIncoherent,
        )
        .unwrap();
        assert_eq!(answer.state, MeasureState::BelowFloor);
        assert_eq!(answer.excess_rms_dbfs, None);
        assert_eq!(
            subtract_interface_noise(
                control.interface_only,
                Some(control),
                NoiseRelation::IndependentlyVerifiedIncoherent
            ),
            Err(HardwareNoiseError::ReusedCapture)
        );
        let changed = observed.map(|mut take| {
            take.window.analysis_id += 1;
            take
        });
        assert_eq!(
            subtract_interface_noise(
                changed,
                Some(control),
                NoiseRelation::IndependentlyVerifiedIncoherent
            ),
            Err(HardwareNoiseError::Uncalibrated)
        );
    }
}
