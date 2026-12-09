//! U30 offline level baseline. No I/O, hardware routing or delay publication.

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
    if (sent_rms_dbfs - baseline.sent_rms_dbfs).abs() > 0.02 {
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
}
