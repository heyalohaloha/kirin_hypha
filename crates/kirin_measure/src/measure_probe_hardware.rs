//! U30 offline level baseline. No I/O, hardware routing or delay publication.

use crate::measure_presentation::repeats::subtraction_roundoff;
use crate::measure_probe_delay::{consistent_pilot_takes, DelayError, PilotTake};

#[path = "measure_hardware_calibration_set.rs"]
pub mod calibration_set;
#[path = "measure_hardware_noise.rs"]
pub mod noise;
#[path = "measure_hardware_response.rs"]
pub mod response;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct HardwareContext {
    pub sample_rate_hz: u32,
    pub input_path_id: u64,
    pub output_path_id: u64,
    /// Changes whenever the I/O gain, interface clock or routing is changed.
    pub configuration_epoch: u64,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct HardwareBaseline {
    pub context: HardwareContext,
    pub calibration_id: u64,
    /// RMS at the input and returned input of the interface-only loopback.
    pub sent_rms_dbfs: f64,
    pub returned_rms_dbfs: f64,
    /// Explicit reference entered by the operator; never inferred from dBFS.
    pub level_reference: Option<HardwareLevelReference>,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct HardwareLevelReference {
    pub digital_rms_dbfs: f64,
    pub analog_dbu: f64,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct HardwareLevel {
    pub calibration_id: u64,
    pub relative_gain_db: f64,
    pub returned_dbu: Option<f64>,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum HardwareLevelError {
    Invalid,
    Uncalibrated,
}

fn valid_dbfs(value: f64) -> bool {
    value.is_finite() && (-140.0..0.0).contains(&value)
}

/// The nominal ±0.02 dB window is inclusive. Compensate only for the
/// representation error of subtracting these already-validated dBFS values.
fn same_stimulus_level(observed: f64, reference: f64) -> bool {
    const LIMIT_DB: f64 = 0.02;
    (observed - reference).abs() <= LIMIT_DB + subtraction_roundoff(observed, reference, LIMIT_DB)
}

pub fn relative_hardware_level(
    context: HardwareContext,
    baseline: Option<HardwareBaseline>,
    sent_rms_dbfs: f64,
    returned_rms_dbfs: f64,
) -> Result<HardwareLevel, HardwareLevelError> {
    if !(8_000..=384_000).contains(&context.sample_rate_hz)
        || context.input_path_id == 0
        || context.output_path_id == 0
        || context.configuration_epoch == 0
        || !valid_dbfs(sent_rms_dbfs)
        || !valid_dbfs(returned_rms_dbfs)
    {
        return Err(HardwareLevelError::Invalid);
    }
    let baseline = baseline
        .filter(|b| b.context == context && b.calibration_id != 0)
        .ok_or(HardwareLevelError::Uncalibrated)?;
    if !valid_dbfs(baseline.sent_rms_dbfs) || !valid_dbfs(baseline.returned_rms_dbfs) {
        return Err(HardwareLevelError::Uncalibrated);
    }
    // Nonlinear devices respond differently to different stimulus levels.
    if !same_stimulus_level(sent_rms_dbfs, baseline.sent_rms_dbfs) {
        return Err(HardwareLevelError::Uncalibrated);
    }
    let returned_dbu = baseline
        .level_reference
        .filter(|r| valid_dbfs(r.digital_rms_dbfs) && r.analog_dbu.is_finite())
        .map(|r| returned_rms_dbfs + (r.analog_dbu - r.digital_rms_dbfs))
        .filter(|v| v.is_finite());
    Ok(HardwareLevel {
        calibration_id: baseline.calibration_id,
        relative_gain_db: (returned_rms_dbfs - sent_rms_dbfs)
            - (baseline.returned_rms_dbfs - baseline.sent_rms_dbfs),
        returned_dbu,
    })
}

/// Three independent chirp captures of an interface-only path, bound to
/// the actual rate and the interface routing/gain configuration.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct HardwareDelayBaseline {
    context: HardwareContext,
    calibration_id: u64,
    captures: [PilotTake; 3],
    lag_samples: f64,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct HardwareRoundTripDelay {
    pub calibration_id: u64,
    pub hardware_included_samples: f64,
    pub interface_only_samples: f64,
    /// Signed comparison, not a correction to apply to the audio stream.
    pub difference_samples: f64,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum HardwareDelayError {
    Invalid,
    Uncalibrated,
    Delay(DelayError),
}

impl HardwareDelayBaseline {
    pub fn from_interface_only(
        context: HardwareContext,
        calibration_id: u64,
        captures: [PilotTake; 3],
    ) -> Result<Self, HardwareDelayError> {
        if calibration_id == 0 {
            return Err(HardwareDelayError::Invalid);
        }
        let lag_samples = verified_hardware_lag(context, captures)?;
        Ok(Self {
            context,
            calibration_id,
            captures,
            lag_samples,
        })
    }
}

fn verified_hardware_lag(
    context: HardwareContext,
    captures: [PilotTake; 3],
) -> Result<f64, HardwareDelayError> {
    if !(8_000..=384_000).contains(&context.sample_rate_hz)
        || context.input_path_id == 0
        || context.output_path_id == 0
        || context.configuration_epoch == 0
        || captures
            .iter()
            .any(|take| take.sample_rate_hz() != context.sample_rate_hz)
    {
        return Err(HardwareDelayError::Invalid);
    }
    consistent_pilot_takes(captures).map_err(HardwareDelayError::Delay)
}

pub fn relative_roundtrip_delay(
    context: HardwareContext,
    baseline: Option<HardwareDelayBaseline>,
    captures: [PilotTake; 3],
) -> Result<HardwareRoundTripDelay, HardwareDelayError> {
    let baseline = baseline
        .filter(|baseline| baseline.context == context)
        .ok_or(HardwareDelayError::Uncalibrated)?;
    if captures.iter().any(|take| {
        baseline
            .captures
            .iter()
            .any(|original| take.capture_epoch() == original.capture_epoch())
    }) {
        return Err(HardwareDelayError::Delay(DelayError::NoProof));
    }
    let hardware_included_samples = verified_hardware_lag(context, captures)?;
    Ok(HardwareRoundTripDelay {
        calibration_id: baseline.calibration_id,
        hardware_included_samples,
        interface_only_samples: baseline.lag_samples,
        difference_samples: hardware_included_samples - baseline.lag_samples,
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    const CTX: HardwareContext = HardwareContext {
        sample_rate_hz: 48_000,
        input_path_id: 1,
        output_path_id: 2,
        configuration_epoch: 3,
    };
    const BASE: HardwareBaseline = HardwareBaseline {
        context: CTX,
        calibration_id: 12,
        sent_rms_dbfs: -18.0,
        returned_rms_dbfs: -20.4,
        level_reference: None,
    };

    #[test]
    fn removes_interface_loss_without_inventing_analog_level() {
        assert_eq!(
            relative_hardware_level(CTX, None, -18.0, -17.4),
            Err(HardwareLevelError::Uncalibrated)
        );
        let relative = relative_hardware_level(CTX, Some(BASE), -18.0, -17.4).unwrap();
        assert!((relative.relative_gain_db - 3.0).abs() <= 0.02);
        assert_eq!(relative.returned_dbu, None);
        let calibrated = HardwareBaseline {
            level_reference: Some(HardwareLevelReference {
                digital_rms_dbfs: -18.0,
                analog_dbu: 4.0,
            }),
            ..BASE
        };
        let answer = relative_hardware_level(CTX, Some(calibrated), -18.0, -17.4).unwrap();
        assert!((answer.returned_dbu.unwrap() - 4.6).abs() <= 0.02);
    }

    #[test]
    fn changed_interface_epoch_or_stimulus_cannot_reuse_a_baseline() {
        let changed = HardwareContext {
            configuration_epoch: 4,
            ..CTX
        };
        assert_eq!(
            relative_hardware_level(changed, Some(BASE), -18.0, -17.4),
            Err(HardwareLevelError::Uncalibrated)
        );
        assert_eq!(
            relative_hardware_level(CTX, Some(BASE), -20.0, -17.4),
            Err(HardwareLevelError::Uncalibrated)
        );
    }

    #[test]
    fn hardware_roundtrip_requires_independent_stable_chirps_and_matching_calibration() {
        use crate::measure_probe_gate::Route;
        use crate::measure_probe_signal::{Probe, ProbePlan};

        let table = ProbePlan {
            rate_hz: CTX.sample_rate_hz,
            seed: 1,
            sync_peak_dbfs: Some(-30.0),
            probe: Probe::Sine {
                hz: 1_000.0,
                frames: 64,
                peak_dbfs: -18.0,
            },
        }
        .build_offline()
        .unwrap();
        let pilot = &table.samples()[..table.sync_frames()];
        let captures = |first_epoch, lags: [usize; 3]| {
            std::array::from_fn(|i| {
                let mut captured = vec![0.0; pilot.len() + 100];
                captured[lags[i]..lags[i] + pilot.len()].copy_from_slice(pilot);
                PilotTake::from_capture(
                    Route {
                        plan: 1,
                        prepare_epoch: 1,
                        exact_pair: 1,
                    },
                    first_epoch + i as u64,
                    CTX.sample_rate_hz,
                    pilot,
                    &captured,
                    100,
                )
                .unwrap()
            })
        };
        let reference = captures(1, [20; 3]);
        let measured = captures(4, [37; 3]);
        let baseline = HardwareDelayBaseline::from_interface_only(CTX, 12, reference).unwrap();
        let relative = relative_roundtrip_delay(CTX, Some(baseline), measured).unwrap();
        assert_eq!(relative.calibration_id, 12);
        assert!((relative.hardware_included_samples - 37.0).abs() < 0.01);
        assert!((relative.interface_only_samples - 20.0).abs() < 0.01);
        assert!((relative.difference_samples - 17.0).abs() < 0.01);
        assert_eq!(
            relative_roundtrip_delay(CTX, Some(baseline), reference),
            Err(HardwareDelayError::Delay(DelayError::NoProof)),
        );
        assert_eq!(
            relative_roundtrip_delay(CTX, Some(baseline), captures(7, [37, 39, 37])),
            Err(HardwareDelayError::Delay(DelayError::Unstable)),
        );
        let changed = HardwareContext {
            configuration_epoch: 4,
            ..CTX
        };
        assert_eq!(
            relative_roundtrip_delay(changed, Some(baseline), measured),
            Err(HardwareDelayError::Uncalibrated),
        );
    }
}
