//! Source tables that need more than one generator call.
use super::super::super::{Probe, ProbeTable};
use super::super::StimulusProgram;
use super::super::{ProbeError, ProbePlan};
use std::num::NonZeroU64;

pub(super) fn pink_at_lufs(rate: u32, seed: u64, ceiling: f64) -> Result<ProbeTable, ProbeError> {
    use ebur128::{EbuR128, Mode};
    let err = ProbeError::InvalidLevel;
    let mut t = ProbePlan {
        rate_hz: rate,
        seed,
        sync_peak_dbfs: None,
        probe: Probe::Pink {
            frames: rate * 4,
            peak_dbfs: -12.,
        },
    }
    .build_offline()?;
    for _ in 0..3 {
        let mut meter = EbuR128::new(2, rate, Mode::I).map_err(|_| err)?;
        let stereo: Vec<_> = t.samples().iter().flat_map(|&x| [x, x]).collect();
        meter.add_frames_f32(&stereo).map_err(|_| err)?;
        let current = meter.loudness_global().map_err(|_| err)?;
        if !current.is_finite() {
            return Err(err);
        }
        if (current + 20.).abs() < 0.01 {
            let cap = super::super::super::amplitude(ceiling)? as f32;
            if t.samples().iter().all(|v| v.abs() <= cap) {
                return Ok(t);
            }
            return Err(err);
        }
        let g = 10_f64.powf((-20. - current) / 20.);
        for v in t.samples.iter_mut() {
            *v = (f64::from(*v) * g) as f32;
        }
    }
    Err(err)
}

pub(super) fn single_table(id: NonZeroU64, t: ProbeTable) -> StimulusProgram {
    StimulusProgram {
        recipe_id: id,
        digest: t.program_digest(),
        parts: std::iter::once(0..t.samples().len()).collect(),
        table: t,
    }
}
