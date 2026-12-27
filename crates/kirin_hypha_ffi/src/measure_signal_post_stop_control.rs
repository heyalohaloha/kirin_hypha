// The non-RT side of one POST trial: what the control owner may tell the callback.
pub struct SignalPostStopControl {
    binding: ProbeRunBinding,
    signals: Arc<StopSignals>,
}
impl SignalPostStopControl {
    pub(super) fn request_floor_before_publication(&self) {
        self.signals
            .independent_floor
            .store(true, Ordering::Release);
    }
    /// Before publication only.
    pub(super) fn expect_successor(&self) {
        self.signals.continues.store(true, Ordering::Release);
    }
    pub(super) fn await_product_delay(&self) {
        self.signals.product.store(true, Ordering::Release);
        self.signals
            .measured_delay
            .store(u64::MAX, Ordering::Release);
    }
    pub(super) fn finish_product_delay(&self, measured: Option<u32>) {
        let _ = self.signals.measured_delay.compare_exchange(
            u64::MAX,
            measured.map_or(0, |n| u64::from(n) + 1),
            Ordering::AcqRel,
            Ordering::Acquire,
        );
    }
    pub fn request_capture(&self, press: &SignalExplicitPress) -> bool {
        let Some(sequence) = press.sequence_for(self.binding) else {
            return false;
        };
        self.signals
            .start_requested
            .compare_exchange(0, sequence, Ordering::AcqRel, Ordering::Acquire)
            .is_ok()
    }
    pub(crate) fn note_native_pre_end(&self, clock: u64, epoch: u64, end: i64) {
        // The sole control owner receives receipts in order. A later missing
        // or suppressed Rust write cannot match an older native end.
        self.signals.native_clock.store(clock, Ordering::Relaxed);
        self.signals.native_epoch.store(epoch, Ordering::Relaxed);
        self.signals.native_end.store(end, Ordering::Release);
    }
    /// PRE of this run has returned its stopped receipt: it is silent for good.
    pub fn pre_has_stopped(&self) -> bool {
        self.signals.pre_stop.load(Ordering::Acquire) != 0
    }

    pub fn note_pre_stopped(&self, stopped: SignalPreStopped) -> Result<(), SignalPreStopped> {
        let Some((completed, attempted, candidate_end)) = stopped.output_evidence(self.binding)
        else {
            return Err(stopped);
        };
        let protected = attempted && self.signals.product.load(Ordering::Acquire);
        let state = match (completed, protected) {
            (true, true) => PRODUCT_WAVEFORM_COMPLETED,
            (true, false) => STOP_AFTER_WAVEFORM,
            (false, true) => STOP_WITH_PRODUCT_OUTPUT_UNPROVEN,
            (false, false) => STOP_INTERRUPTED,
        };
        if let Some(end) = candidate_end.filter(|e| e.position > 0) {
            self.signals
                .candidate_clock
                .store(end.clock_id, Ordering::Relaxed);
            self.signals
                .candidate_epoch
                .store(end.epoch, Ordering::Relaxed);
            self.signals
                .candidate_end
                .store(end.position, Ordering::Release);
        }
        if self
            .signals
            .pre_stop
            .compare_exchange(0, state, Ordering::AcqRel, Ordering::Acquire)
            .is_err()
        {
            return Err(stopped);
        }
        Ok(())
    }
    /// PRE ended inside its own program, so this take has nothing to read.
    pub(super) fn pre_stopped_short(&self) -> bool {
        matches!(
            self.signals.pre_stop.load(Ordering::Acquire),
            STOP_INTERRUPTED | STOP_WITH_PRODUCT_OUTPUT_UNPROVEN
        )
    }
    /// The sound was sent, and read unless the chain drowned it; the input of
    /// POST has not fallen quiet yet.
    pub(super) fn only_the_tail_is_left(&self) -> bool {
        self.signals.pre_stop.load(Ordering::Acquire) == PRODUCT_WAVEFORM_COMPLETED
            && (self.signals.sounds.load(Ordering::Acquire)
                || !matches!(
                    self.signals.measured_delay.load(Ordering::Acquire),
                    0 | u64::MAX
                ))
    }
    /// The explicit user release is tentative: a new exact, still-muted
    /// POST callback must itself confirm that the tail is quiet.
    pub fn request_quiet_release(&self) -> bool {
        self.signals.request_release()
    }
    pub(super) fn forget_release(&self) {
        self.signals.forget_release();
    }
    /// The user may restore the output: never while the owner is live and PRE
    /// has not stopped.
    pub fn may_release(&self, owner_revoked: bool) -> bool {
        owner_revoked || self.pre_has_stopped()
    }
}
impl StopSignals {
    fn request_release(&self) -> bool {
        (matches!(
            self.pre_stop.load(Ordering::Acquire),
            STOP_INTERRUPTED | STOP_AFTER_WAVEFORM
        ) || self.protected_ready.load(Ordering::Acquire))
            && !self.quiet_release.swap(true, Ordering::AcqRel)
    }
    fn forget_release(&self) {
        self.quiet_release.store(false, Ordering::Release);
    }
    fn reset_protected_drain(&self) {
        self.protected_ready.store(false, Ordering::Release);
        self.forget_release();
    }
    fn confirmed_drain(&self, clock: ProbeRenderClock) -> Option<i64> {
        let end = self.candidate_end.load(Ordering::Acquire);
        (end > 0
            && end == self.native_end.load(Ordering::Acquire)
            && clock.clock_id == self.candidate_clock.load(Ordering::Relaxed)
            && clock.epoch == self.candidate_epoch.load(Ordering::Relaxed)
            && clock.clock_id == self.native_clock.load(Ordering::Relaxed)
            && clock.epoch == self.native_epoch.load(Ordering::Relaxed))
        .then_some(end)
    }
}
