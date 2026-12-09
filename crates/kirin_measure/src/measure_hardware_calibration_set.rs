//! U30 gather baseline evidence under one immutable calibration identity.
//! Individual corrections still validate their own fresh hardware evidence.
use super::{
    noise::{
        subtract_interface_noise, CorrectedHardwareNoise, HardwareNoiseError, NoiseBaseline,
        NoiseCapture, NoiseRelation,
    },
    relative_hardware_level, relative_roundtrip_delay,
    response::{
        subtract_interface_response, CorrectedHardwareResponse, HardwareResponseBaseline,
        HardwareResponseError, RawSweepCapture,
    },
    HardwareBaseline, HardwareContext, HardwareDelayBaseline, HardwareDelayError, HardwareLevel,
    HardwareLevelError, HardwareRoundTripDelay,
};
use crate::measure_probe_delay::PilotTake;

#[derive(Clone, Copy, Debug, Default)]
pub struct CalibrationParts<'a> {
    pub level: Option<HardwareBaseline>,
    pub delay: Option<HardwareDelayBaseline>,
    pub response: Option<HardwareResponseBaseline<'a>>,
    pub noise: Option<NoiseBaseline>,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum CalibrationPart {
    Level,
    Delay,
    Response,
    Noise,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum CalibrationSetError {
    InvalidIdentity,
    NoBaseline,
    ForeignPart(CalibrationPart),
}

#[derive(Clone, Copy, Debug)]
pub struct HardwareCalibrationSet<'a> {
    context: HardwareContext,
    id: u64,
    parts: CalibrationParts<'a>,
}

impl<'a> HardwareCalibrationSet<'a> {
    pub fn new(
        context: HardwareContext,
        id: u64,
        parts: CalibrationParts<'a>,
    ) -> Result<Self, CalibrationSetError> {
        if !(8_000..=384_000).contains(&context.sample_rate_hz)
            || context.input_path_id == 0
            || context.output_path_id == 0
            || context.configuration_epoch == 0
            || id == 0
        {
            return Err(CalibrationSetError::InvalidIdentity);
        }
        if parts.level.is_none()
            && parts.delay.is_none()
            && parts.response.is_none()
            && parts.noise.is_none()
        {
            return Err(CalibrationSetError::NoBaseline);
        }
        let foreign = |part| Err(CalibrationSetError::ForeignPart(part));
        if parts
            .level
            .is_some_and(|base| base.context != context || base.calibration_id != id)
        {
            return foreign(CalibrationPart::Level);
        }
        if parts
            .delay
            .is_some_and(|base| base.context != context || base.calibration_id != id)
        {
            return foreign(CalibrationPart::Delay);
        }
        if parts
            .response
            .is_some_and(|base| base.capture.context != context || base.calibration_id != id)
        {
            return foreign(CalibrationPart::Response);
        }
        if parts.noise.is_some_and(|base| {
            base.calibration_id != id
                || base
                    .interface_only
                    .iter()
                    .any(|take| take.window.context != context)
        }) {
            return foreign(CalibrationPart::Noise);
        }
        Ok(Self { context, id, parts })
    }

    pub fn calibration_id(&self) -> u64 {
        self.id
    }

    pub fn level(
        &self,
        context: HardwareContext,
        sent_rms_dbfs: f64,
        returned_rms_dbfs: f64,
    ) -> Result<HardwareLevel, HardwareLevelError> {
        if context != self.context {
            return Err(HardwareLevelError::Uncalibrated);
        }
        relative_hardware_level(context, self.parts.level, sent_rms_dbfs, returned_rms_dbfs)
    }

    pub fn delay(
        &self,
        context: HardwareContext,
        captures: [PilotTake; 3],
    ) -> Result<HardwareRoundTripDelay, HardwareDelayError> {
        if context != self.context {
            return Err(HardwareDelayError::Uncalibrated);
        }
        relative_roundtrip_delay(context, self.parts.delay, captures)
    }

    pub fn response(
        &self,
        capture: RawSweepCapture<'_>,
    ) -> Result<CorrectedHardwareResponse, HardwareResponseError> {
        if capture.context != self.context {
            return Err(HardwareResponseError::Uncalibrated);
        }
        subtract_interface_response(capture, self.parts.response)
    }

    pub fn noise(
        &self,
        captures: [NoiseCapture; 3],
        relation: NoiseRelation,
    ) -> Result<CorrectedHardwareNoise, HardwareNoiseError> {
        if captures
            .iter()
            .any(|take| take.window.context != self.context)
        {
            return Err(HardwareNoiseError::Uncalibrated);
        }
        subtract_interface_noise(captures, self.parts.noise, relation)
    }
}

#[cfg(test)]
mod tests {
    use super::super::noise::NoiseWindow;
    use super::*;
    use crate::measure_probe_response::ResponseBin;

    const CTX: HardwareContext = HardwareContext {
        sample_rate_hz: 48_000,
        input_path_id: 1,
        output_path_id: 2,
        configuration_epoch: 3,
    };
    const ID: u64 = 15;

    fn level() -> HardwareBaseline {
        HardwareBaseline {
            context: CTX,
            calibration_id: ID,
            sent_rms_dbfs: -18.0,
            returned_rms_dbfs: -20.0,
            level_reference: None,
        }
    }

    fn noise_captures(context: HardwareContext, epoch: u64, level: f64) -> [NoiseCapture; 3] {
        std::array::from_fn(|i| NoiseCapture {
            window: NoiseWindow {
                context,
                band_low_hz: 100.0,
                band_high_hz: 1000.0,
                frames: 48_000,
                analysis_id: 3,
            },
            capture_epoch: epoch + i as u64,
            rms_dbfs: level,
        })
    }

    #[test]
    fn one_calibration_id_is_used_for_both_available_outputs_without_inventing_missing_evidence() {
        let set = HardwareCalibrationSet::new(
            CTX,
            ID,
            CalibrationParts {
                level: Some(level()),
                noise: Some(NoiseBaseline {
                    calibration_id: ID,
                    interface_only: noise_captures(CTX, 1, -120.0),
                }),
                ..CalibrationParts::default()
            },
        )
        .unwrap();
        assert_eq!(
            set.level(CTX, -18.0, -17.0).unwrap().calibration_id,
            set.calibration_id()
        );
        assert_eq!(
            set.noise(
                noise_captures(CTX, 4, -80.0),
                NoiseRelation::IndependentlyVerifiedIncoherent
            )
            .unwrap()
            .calibration_id,
            ID
        );
        let bins = [ResponseBin {
            hz: 100.0,
            gain_db: Some(0.0),
            phase_radians: Some(0.0),
            group_delay_seconds: None,
        }];
        assert!(matches!(
            set.response(RawSweepCapture {
                context: CTX,
                sweep_id: 1,
                capture_epoch: 10,
                stimulus_rms_dbfs: -18.0,
                bins: &bins,
            }),
            Err(HardwareResponseError::Uncalibrated)
        ));
        let changed = HardwareContext {
            configuration_epoch: 4,
            ..CTX
        };
        assert_eq!(
            set.level(changed, -18.0, -17.0),
            Err(HardwareLevelError::Uncalibrated)
        );
    }

    #[test]
    fn old_calibration_or_reconfigured_route_cannot_supply_one_part_of_the_new_set() {
        let old = NoiseBaseline {
            calibration_id: ID - 1,
            interface_only: noise_captures(CTX, 1, -120.0),
        };
        let mut parts = CalibrationParts {
            level: Some(level()),
            noise: Some(old),
            ..CalibrationParts::default()
        };
        assert!(matches!(
            HardwareCalibrationSet::new(CTX, ID, parts),
            Err(CalibrationSetError::ForeignPart(CalibrationPart::Noise))
        ));
        let changed = HardwareContext {
            configuration_epoch: 4,
            ..CTX
        };
        parts.noise = Some(NoiseBaseline {
            calibration_id: ID,
            interface_only: noise_captures(changed, 1, -120.0),
        });
        assert!(matches!(
            HardwareCalibrationSet::new(CTX, ID, parts),
            Err(CalibrationSetError::ForeignPart(CalibrationPart::Noise))
        ));
    }
}
