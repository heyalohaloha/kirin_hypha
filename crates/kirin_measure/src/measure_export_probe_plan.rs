//! Reconstruct only the reference table described by one exact v1 plan.
//! This is non-RT calculation, not a route admission or a playback entry.
use super::{Plan, SignalKind};
use crate::measure_probe_signal::{
    Probe, ProbeError, ProbePlan, ProbeTable, RESPONSE_FRAMES, RESPONSE_SWEEP_RATE_FRACTION,
    RESPONSE_SWEEP_START_HZ,
};

impl Plan {
    pub fn build_recorded_probe_reference(&self, rate_hz: u32) -> Result<ProbeTable, ProbeError> {
        let exact_frames = self
            .recorded_capture_frames()
            .ok_or(ProbeError::InvalidFrames)?;
        let body = u32::try_from(self.duration_samples).map_err(|_| ProbeError::InvalidFrames)?;
        let only_level = || match self.levels_dbfs.as_slice() {
            [level] => Ok(*level),
            _ => Err(ProbeError::InvalidLevel),
        };
        let only_frequency = || match self.frequencies_hz.as_slice() {
            [hz] => Ok(*hz),
            _ => Err(ProbeError::InvalidFrequency),
        };
        let steps;
        let probe = match self.signal {
            Some(SignalKind::Sine) => Probe::Sine {
                hz: only_frequency()?,
                frames: body,
                peak_dbfs: only_level()?,
            },
            Some(SignalKind::Steps) => {
                steps = self.recorded_steps().ok_or(ProbeError::InvalidFrames)?;
                Probe::Steps {
                    hz: only_frequency()?,
                    steps: &steps,
                }
            }
            Some(SignalKind::Sweep) if body == RESPONSE_FRAMES => {
                // This v1 stimulus has a fixed emitted range. A document
                // may request a subset of that grid, never points above or
                // below the actual sweep. Do not stretch it to fit metadata.
                let covered =
                    RESPONSE_SWEEP_START_HZ..=f64::from(rate_hz) * RESPONSE_SWEEP_RATE_FRACTION;
                if self.frequencies_hz.iter().any(|hz| !covered.contains(hz)) {
                    return Err(ProbeError::InvalidFrequency);
                }
                Probe::Sweep {
                    peak_dbfs: only_level()?,
                }
            }
            Some(SignalKind::Pink) if self.seed.is_some() => Probe::Pink {
                frames: body,
                peak_dbfs: only_level()?,
            },
            _ => return Err(ProbeError::InvalidFrames),
        };
        // Only the pink generator uses the seed, and there it was required.
        let table = ProbePlan {
            rate_hz,
            seed: self.seed.unwrap_or_default(),
            sync_peak_dbfs: self.sync_prefix.map(|prefix| prefix.peak_dbfs),
            probe,
        }
        .build_offline()?;
        if u64::try_from(table.samples().len()).ok() != Some(exact_frames) {
            return Err(ProbeError::InvalidFrames);
        }
        Ok(table)
    }
}
