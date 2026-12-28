//! Finish one proved 400 ms SOUND observation, never the whole scrolling plot.
//! No re-measurement and no file access. Destination consent stays with U31.
use super::*;
use kirin_measure::{
    measure_completed_document::CompletedRepeat,
    measure_export::{Metric, Plan, Wrapper},
    measure_presentation::MeasureState,
    meter_delta_history::{SoundPairPoint, TimeComparisonView},
};
use std::{
    num::NonZeroU64,
    time::{Instant, SystemTime, UNIX_EPOCH},
};

pub(crate) struct SoundHost<'a> {
    pub wrapper: Wrapper,
    pub buffer_frames: u32,
    pub version: &'a str,
    pub daw: &'a str,
}

fn row(id: &str, unit: &str, value: f64) -> Metric {
    Metric {
        id: id.into(),
        unit: unit.into(),
        value: Some(value),
        basis: Basis::Raw,
        spread: None,
        state: MeasureState::Measured,
        evidence: None,
        curve: vec![],
    }
}

impl KirinMeasureDisplayOwner {
    pub(crate) fn observe_sound(
        &mut self,
        view: &TimeComparisonView,
        last: SoundPairPoint,
        host: SoundHost<'_>,
    ) -> Option<()> {
        let joined = view.point.as_ref()?;
        let post = joined.wire;
        let pre = view.paired_pre?;
        let (clock, end) = post.exact_key()?;
        if post.observed != last.observed
            || post.observed != view.cutoff
            || post.span != view.post_span
            || pre.span != view.pre_span
            || pre.span.sample_rate == 0
            || pre.span.sample_rate != post.span.sample_rate
            || pre.exact_key() != Some((clock, end))
            || !post.window_proven(0)
            || !pre.window_proven(0)
            || pre.values[0] != Some(last.pre_lufs_m)
            || post.values[0] != Some(last.delta_lu)
            // The TIME join admitted this exact POST-minus-PRE f64 once.
            // Do not freeze another cached POST value beside that proof.
            || !last.post_lufs_m.is_finite()
            || (last.post_lufs_m - last.pre_lufs_m) != last.delta_lu
            || host.version.trim().is_empty()
            || host.daw.trim().is_empty()
            || host.buffer_frames == 0
            || self.pending.is_some()
        {
            return None;
        }
        // A second editor must not advance an open file chooser's selection.
        if self.files.has_request() {
            return None;
        }
        let key = (
            joined.completed,
            view.binding_revision,
            view.post_span.token,
        );
        if self.sound_key == Some(key) {
            return Some(());
        }
        let rate = view.post_span.sample_rate;
        let frames = (u64::from(rate) * 400).div_ceil(1000);
        let start = end.checked_sub(i64::try_from(frames).ok()?)?;
        // JSON v1 readers require exact signed sample positions.
        if [start, end]
            .iter()
            .any(|x| x.unsigned_abs() > (1 << 53) - 1)
        {
            return None;
        }
        let age = Instant::now().checked_duration_since(joined.completed)?;
        let measured = SystemTime::now()
            .checked_sub(age)?
            .duration_since(UNIX_EPOCH)
            .ok()?;
        let context = MeasureRunContext {
            project_hash: view.project_hash.clone(),
            pre_instance_id: view.pre_instance_id.clone(),
            post_instance_id: view.post_instance_id.clone(),
            wrapper: host.wrapper,
            sample_rate_hz: rate,
            buffer_frames: host.buffer_frames,
            source: Source::Sound {
                start_sample: start,
                end_sample_exclusive: end,
            },
            plan: Plan {
                id: "sound-lufs-m".into(),
                signal: None,
                seed: None,
                levels_dbfs: vec![],
                frequencies_hz: vec![],
                step_frames: vec![],
                sync_prefix: None,
                duration_samples: frames,
                repeats: 1,
                delay_samples: None,
                calibration_id: None,
            },
        };
        let observed = CompletedLocalMeasurement {
            observed_context: context.clone(),
            observed_points: 1,
            observed_repeats: vec![CompletedRepeat {
                capture_id: NonZeroU64::new(last.observed)?,
                frames,
            }],
            measured_at_unix_ms: measured.as_millis().try_into().ok()?,
            hypha_version: host.version.into(),
            os: std::env::consts::OS.into(),
            daw: host.daw.into(),
            pair_name: String::new(),
            condition_name: if clock == 1 { "Project" } else { "Render" }.into(),
            results: vec![
                row("pre_lufs_m", "LUFS", last.pre_lufs_m),
                row("post_lufs_m", "LUFS", last.post_lufs_m),
                row("delta_lu", "LU", last.delta_lu),
            ],
        };
        let endpoint = self.begin_local_result(context, NonZeroU32::MIN)?;
        let completed = endpoint.complete(observed);
        self.receive_terminal();
        completed.ok()?;
        if !matches!(self.display_state(), RunState::Ready(_)) {
            return None;
        }
        self.sound_key = Some(key);
        Some(())
    }
}

#[cfg(test)]
#[path = "measure_sound_result_tests.rs"]
mod tests;
