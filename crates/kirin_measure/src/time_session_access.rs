//! Non-RT TIME access and worker-span retirement, separate from measurement feeding.
use super::*;
impl MeterSession {
    /// Same run and a complete short-term aperture, never the ongoing Session maximum.
    pub(super) fn observe_run_max_s(
        maximum: &mut Option<(u64, f64)>,
        sample_rate: u32,
        clock: crate::meter_clock::MeterObservationClock,
        lufs_s: Option<f64>,
    ) {
        let run = clock.run_id;
        if !clock.usable_for_history || run == 0 || maximum.is_some_and(|(id, _)| id != run) {
            *maximum = None;
        }
        if clock.usable_for_history
            && run != 0
            && clock.continuous_frames >= 3 * u64::from(sample_rate)
        {
            if let Some(s) = lufs_s.filter(|s| s.is_finite()) {
                *maximum = Some((run, maximum.map_or(s, |(_, old)| old.max(s))));
            }
        }
    }

    /// New input and Stop can retire an old run before the next observation closes.
    pub(super) fn active_run_max_lufs_s(&self) -> Option<(u64, f64)> {
        let active = self.clock.current_input_run();
        self.run_max_lufs_s.filter(|(run, _)| Some(*run) == active)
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

    /// Exact live RUN identity for the optional Watch summary. Do not allocate
    /// or recompute Session statistics to verify the producer's boundary.
    pub fn current_time_run(&self) -> Option<(TimeSourceSpan, u64, u64)> {
        let point = self.time.latest()?.wire;
        (self.time_is_active()
            && point.usable
            && point.run != 0
            && point.span == self.time_source_span()
            && point.observed == self.observed_frames)
            .then_some((point.span, point.run, point.observed))
    }

    pub fn time_raw_tail(&self, capacity: usize) -> Vec<TimeRawPoint> {
        self.time.tail(capacity)
    }

    /// Which passage each recent observation belongs to, across position jumps.
    pub fn recent_passes(&self) -> Vec<crate::pass_facts::PassPoint> {
        self.time.passes()
    }

    /// Latest exact observation without allocating a one-element history.
    pub fn time_raw_latest(&self) -> Option<&TimeRawPoint> {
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
