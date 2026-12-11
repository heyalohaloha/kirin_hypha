//! Non-RT TIME access and worker-span retirement, separate from measurement feeding.
use super::*;
impl MeterSession {
    /// Same run and a complete short-term aperture, never the ongoing Session maximum.
    /// Takes only the two fields it needs so the measurement closure that calls it
    /// keeps disjoint field borrows (it runs while `self.engine` is borrowed).
    pub(super) fn observe_run_max_s(
        run_max_lufs_s: &mut Option<(u64, f64)>,
        sample_rate: u32,
        clock: crate::meter_clock::MeterObservationClock,
        lufs_s: Option<f64>,
    ) {
        let run = clock.run_id;
        if !clock.usable_for_history || run == 0 || run_max_lufs_s.is_some_and(|(id, _)| id != run)
        {
            *run_max_lufs_s = None;
        }
        if clock.usable_for_history
            && run != 0
            && clock.continuous_frames >= 3 * u64::from(sample_rate)
        {
            if let Some(s) = lufs_s.filter(|s| s.is_finite()) {
                *run_max_lufs_s = Some((run, run_max_lufs_s.map_or(s, |(_, old)| old.max(s))));
            }
        }
    }

    pub(super) fn current_contiguous_observed_frames(&self) -> u64 {
        self.time
            .latest()
            .filter(|p| p.wire.usable && p.wire.observed == self.observed_frames)
            .map_or(0, |p| p.wire.continuous_frames)
    }

    /// Lightweight local playback fact; reading it does not recompute Session statistics.
    pub fn time_is_active(&self) -> bool {
        self.state == MeterSessionState::Active
    }

    pub fn time_source_span(&self) -> TimeSourceSpan {
        TimeSourceSpan {
            epoch: self.measurement_epoch,
            incarnation: self.history_incarnation,
            generation: self.generation,
            token: self.time.token.load(Ordering::Acquire),
            sample_rate: self.sample_rate,
            channels: self.n_channels as u8,
        }
    }

    pub fn time_span_token(&self) -> Arc<AtomicU64> {
        Arc::clone(&self.time.token)
    }

    pub fn time_raw_tail(&self, capacity: usize) -> Vec<TimeRawPoint> {
        self.time.tail(capacity)
    }

    pub(crate) fn time_raw_latest(&self) -> Option<&TimeRawPoint> {
        self.time.latest()
    }

    /// Publisher cache metadata only; unchanged polls never clone the raw tail.
    pub(crate) fn time_latest_observed(&self) -> Option<u64> {
        self.time.latest_observed()
    }

    /// A replacement worker cannot reuse the old raw publication/proof, while the user's
    /// cumulative Meter Session remains intact. Non-RT watchdog only.
    pub fn retire_time_worker_span(&mut self) {
        self.retire_w5();
        self.time.reset();
        self.clock.break_continuity();
        self.run_max_lufs_s = None;
        self.engine.break_content_continuity();
        self.content_windows.clear();
        self.content_revision = self.content_revision.wrapping_add(1);
        self.history_revision = self.history_revision.wrapping_add(1);
        if self.state != MeterSessionState::Empty {
            self.state = MeterSessionState::Paused;
        }
    }

    pub fn time_history(
        &self,
        resolution: MeterHistoryResolution,
        lower: u64,
        cutoff: u64,
        capacity: usize,
    ) -> Result<Vec<MeterHistoryEntry>, crate::meter_history::TimeHistoryCountOverflow> {
        self.history.time_range(resolution, lower, cutoff, capacity)
    }
}
