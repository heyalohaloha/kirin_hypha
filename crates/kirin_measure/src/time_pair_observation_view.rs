// Included by time_pair_observation.rs: Read-only view of a bounded pair snapshot.
impl TimeComparisonState {
    pub(super) fn view(
        &self,
        pair: &PairKey,
        history: Option<&MeterHistory>,
        resolution: MeterHistoryResolution,
        lower: u64,
        cutoff: u64,
        capacity: usize,
    ) -> Result<Option<TimeComparisonView>, crate::meter_history::TimeHistoryCountOverflow> {
        let Some(binding) = pair.post_binding.as_ref() else {
            return Ok(None);
        };
        let Some(project_hash) = pair
            .instance_dir
            .parent()
            .and_then(|parent| parent.file_name())
            .and_then(|name| name.to_str())
        else {
            return Ok(None);
        };
        let endpoint = self.last_cutoff.min(cutoff);
        Ok(Some(TimeComparisonView {
            binding_revision: binding.generation,
            pre_instance_id: pair.instance_id.clone(),
            project_hash: project_hash.into(),
            owner_id: binding.pair_owner_id.clone(),
            post_instance_id: binding.post_instance_id.clone(),
            claimed_at_bits: binding.claimed_at_bits,
            pre_span: self.pre_span.unwrap_or_default(),
            post_span: self.post_span.unwrap_or_default(),
            pre_run: self.pre_run,
            post_run: self.post_run,
            cutoff: self.last_cutoff,
            point: self.point.clone(),
            paired_pre: self.paired_pre,
            reason: self.reason,
            reference_window_pending: self.reference_window_pending,
            history: history
                .map(|history| history.time_range(resolution, lower, endpoint, capacity))
                .transpose()?
                .unwrap_or_default(),
        }))
    }
}

impl JoinStage {
    /// An unproved origin on one clock kind is proved by the next common playback start.
    /// No usable clock, or two kinds of clock, is not something a restart settles.
    pub(super) fn unjoined_reason(self) -> TimeComparisonReason {
        match self {
            JoinStage::ClockOriginUnproved => TimeComparisonReason::ClockUnverified,
            _ => TimeComparisonReason::Incompatible,
        }
    }
}

impl TimeComparisonState {
    /// PRE's facts for this pair have not arrived yet. Nothing joins across the boundary (the same
    /// retirement as an incompatible one); it is named as a wait, which the next publication ends.
    pub(super) fn wait_for_pre(&mut self) {
        self.fail_without_pre(TimeComparisonReason::Incompatible);
        self.reason = TimeComparisonReason::Waiting;
    }
}

impl TimeComparisonState {
    /// Both values were measured over the same audio: one unbroken position run on each side,
    /// or, for a named passage, the same measured audio however the position jumped inside it.
    fn windows_match(&self, metric: usize, pre: TimeWirePoint, post: TimeWirePoint) -> bool {
        (post.window_proven(metric) && pre.window_proven(metric))
            || post
                .window_frames(metric)
                .zip(pre.pass.zip(post.pass))
                .is_some_and(|(frames, (pre, facts))| {
                    self.common.covers(pre, facts, post.observed, frames)
                })
    }

    pub(super) fn sound_window(
        &self,
        expected: &TimeComparisonView,
        cutoff: u64,
    ) -> Option<Vec<SoundPairPoint>> {
        // A cache refresh between the two UI try-locks cannot substitute a
        // new playback lineage under the earlier authority and cutoff.
        if self.reason != TimeComparisonReason::Active
            || expected.post_span.channels != 2
            || self.post_span != Some(expected.post_span)
            || self.pre_span != Some(expected.pre_span)
            || self.pre_run != expected.pre_run
            || self.post_run != expected.post_run
            || !sound::both_current(expected.point.as_ref(), self.point.as_ref())
        {
            return None;
        }
        // Keep the first lock's upper endpoint, even if the same run joined more points since.
        Some(
            self.sound
                .recent(cutoff, expected.cutoff, expected.post_span.sample_rate),
        )
    }
}

#[cfg(test)]
#[path = "time_pair_observation_tests.rs"]
mod tests;

#[cfg(test)]
#[path = "time_pair_seek_tests.rs"]
mod seek_tests;

#[cfg(test)]
#[path = "time_pair_window_tests.rs"]
mod window_tests;

#[cfg(test)]
#[path = "time_pair_recovery_tests.rs"]
mod recovery_tests;

#[cfg(test)]
#[path = "time_pair_latency_tests.rs"]
mod latency_tests;

#[cfg(test)]
#[path = "time_pair_loop_tests.rs"]
mod loop_tests;

#[cfg(test)]
#[path = "time_pair_transport_start_tests.rs"]
mod transport_start_tests;

#[cfg(test)]
#[path = "time_pair_transport_lag_tests.rs"]
mod transport_lag_tests;

#[cfg(test)]
#[path = "time_pair_w5_tests.rs"]
mod time_pair_w5_tests;

#[cfg(test)]
#[path = "pair_timing_exchange_tests.rs"]
mod pair_timing_exchange_tests;

#[cfg(test)]
#[path = "time_pair_passage_tests.rs"]
mod passage_tests;
