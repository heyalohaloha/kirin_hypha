//! A Session value and its exact processed/pending frame scope, acquired from the same state.
use super::*;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
#[repr(u8)]
pub enum MeterSessionSummaryStatus {
    Empty = 0,
    Complete = 1,
    PendingTail = 2,
}

#[derive(Clone, Debug)]
pub struct MeterSessionSnapshotV2 {
    pub session: MeterSessionSnapshot,
    /// Channel-local sample frames submitted to EBU; summary values refer to this input.
    pub processed_frames: u64,
    /// Accepted frames not yet submitted to EBU. Retained TIME PCM may already be counted.
    pub pending_frames: u64,
    /// Complete includes an ordinary in-flight subchunk during active playback. Counts still
    /// describe the processed prefix; a paused tail or a full unprocessed chunk is pending.
    pub summary_status: MeterSessionSummaryStatus,
    /// Independent localized STOP witness: does not change processed_frames or I/LRA/PLR.
    pub stopped_max_tp: Option<f64>,
    /// The real buffered remainder cannot add a gating step; not a host STOP receipt.
    pub pending_loudness_gates_unchanged: bool,
}

impl MeterSession {
    /// Detached exact EOF receipt for checking whether seal arithmetic can be implemented.
    /// It must not be wired to ordinary Pause or to a reported host frame count alone.
    #[cfg(test)]
    pub(crate) fn seal_exact_offline_tail(
        &mut self,
        generation: u64,
        epoch: u64,
        independently_accepted_frames: u64,
    ) -> bool {
        if self.state != MeterSessionState::Paused
            || generation != self.generation
            || epoch != self.measurement_epoch
            || independently_accepted_frames == 0
            || independently_accepted_frames != self.active_frames
        {
            return false;
        }
        if self.stopped_ebu_cutoff == Some(independently_accepted_frames) {
            return self.snapshot_v2().pending_frames == 0; // Detached receipt is idempotent.
        }
        if self
            .observed_frames
            .checked_add(self.engine.pending_frames())
            != Some(self.active_frames)
        {
            return false;
        }
        let scope = self.snapshot_v2();
        if !self.engine.seal_exact_offline_tail(scope.pending_frames) {
            return false;
        }
        self.stopped_ebu_cutoff = Some(self.active_frames); // no TIME history change
        self.summary = self.engine.cached_session_summary();
        self.maximum.true_peak = self.summary.max_true_peak;
        self.stopped_max_tp = self.summary.max_true_peak;
        true
    }

    pub fn snapshot_v2(&self) -> MeterSessionSnapshotV2 {
        let processed_frames = self
            .engine
            .session_processed_frames()
            .saturating_sub(self.processed_origin_frames);
        let pending_frames = self.active_frames.saturating_sub(processed_frames);
        let summary_status = if self.active_frames == 0 {
            MeterSessionSummaryStatus::Empty
        } else if pending_frames == 0
            || (self.state == MeterSessionState::Active
                && pending_frames < self.engine.next_analysis_chunk_frames())
        {
            MeterSessionSummaryStatus::Complete
        } else {
            MeterSessionSummaryStatus::PendingTail
        };
        MeterSessionSnapshotV2 {
            session: self.snapshot(),
            processed_frames,
            pending_frames,
            summary_status,
            stopped_max_tp: self.stopped_max_tp,
            pending_loudness_gates_unchanged: self.state == MeterSessionState::Paused
                && pending_frames != 0
                && self.engine.pending_loudness_gates_unchanged(pending_frames),
        }
    }
}

#[cfg(test)]
#[path = "meter_session_coverage_tests.rs"]
mod tests;

impl MeterSessionSnapshot {
    pub fn active_seconds(&self) -> f64 {
        if self.sample_rate == 0 {
            0.0
        } else {
            self.active_frames as f64 / self.sample_rate as f64
        }
    }
}
