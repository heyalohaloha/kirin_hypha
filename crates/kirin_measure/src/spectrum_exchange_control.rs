use super::*;

impl SpectrumCoordinator {
    pub(crate) fn active_analysis_mode(&self) -> AnalysisViewMode {
        self.runtime.analysis_mode()
    }

    /// Message/control thread only. Filesystem work remains deferred to the existing IO thread.
    pub fn set_post_visible(&self, visible: bool) {
        {
            let mut session = self.post_session.lock().unwrap_or_else(|e| e.into_inner());
            let previous = self.update_post_visibility(visible);
            if visible && !previous {
                *session = Some(self.new_post_session());
            } else if !visible {
                // Retire this generation before releasing its process-wide slot.
                self.disable_analysis_runtimes();
                self.release_analysis_lease();
                self.store_view(SpectrumViewStatus::Hidden, None, None);
                self.store_mid_side_view(SpectrumViewStatus::Hidden, None);
                self.store_attack_view(AttackPairViewSnapshot::default());
            }
        }
        self.exchange_worker.notify();
    }

    /// UI/control thread only. Optional analysis modes never run in parallel within one POST.
    pub fn set_post_analysis_mode(&self, mode: AnalysisViewMode) -> bool {
        let mut session = match self.post_session.lock() {
            Ok(session) => session,
            Err(poisoned) => poisoned.into_inner(),
        };
        if session.is_none() && self.post_visible() {
            *session = Some(self.new_post_session());
        }
        let changed = self.runtime.analysis_mode() != mode
            || (mode == AnalysisViewMode::Spectrum && self.runtime.mid_side_enabled());
        if mode == AnalysisViewMode::Spectrum && !self.runtime.set_mid_side_enabled(false) {
            return false;
        }
        if !self.runtime.set_analysis_mode(mode) {
            return false;
        }
        self.disable_analysis_runtimes();
        if changed {
            self.retire_post_ui_definition(&mut session);
        }
        let status = if self.post_visible() {
            SpectrumViewStatus::WarmingUp
        } else {
            SpectrumViewStatus::Hidden
        };
        self.store_view(status, None, None);
        self.store_attack_view(AttackPairViewSnapshot {
            status,
            ..Default::default()
        });
        self.exchange_worker.notify();
        true
    }

    /// UI/control thread only. Mid/Side is POST-local and never enters the PRE request protocol.
    pub fn set_post_mid_side_enabled(&self, enabled: bool) -> bool {
        let mut session = match self.post_session.lock() {
            Ok(session) => session,
            Err(poisoned) => poisoned.into_inner(),
        };
        let changed = self.runtime.mid_side_enabled() != enabled;
        if enabled
            && self.runtime.analysis_mode() != AnalysisViewMode::Spectrum
            && !self.runtime.set_analysis_mode(AnalysisViewMode::Spectrum)
        {
            return false;
        }
        if !self.runtime.set_mid_side_enabled(enabled) {
            return false;
        }
        self.disable_analysis_runtimes();
        if changed {
            self.retire_post_ui_definition(&mut session);
        }
        let status = if self.post_visible() {
            SpectrumViewStatus::WarmingUp
        } else {
            SpectrumViewStatus::Hidden
        };
        self.store_view(status, None, None);
        self.store_mid_side_view(status, None);
        self.exchange_worker.notify();
        true
    }

    /// UI/control thread only. The next isolated exchange tick renews the exact request; this
    /// edge itself performs no filesystem access.
    pub fn set_post_channel_mode(&self, mode: SpectrumChannelMode) -> bool {
        // Serialize the mode edge with POST exchange publication. Without this guard, one tick
        // could clone an old exact pair, then publish it after the UI had already selected a new
        // channel definition and cleared the visible frame.
        let mut session = match self.post_session.lock() {
            Ok(session) => session,
            Err(poisoned) => poisoned.into_inner(),
        };
        if session.is_none() && self.post_visible() {
            *session = Some(self.new_post_session());
        }
        let changed = self.runtime.channel_mode() != mode;
        if !self.runtime.set_channel_mode(mode) {
            return false;
        }
        if changed {
            self.retire_post_ui_definition(&mut session);
        }
        let status = if self.post_visible() {
            SpectrumViewStatus::WarmingUp
        } else {
            SpectrumViewStatus::Hidden
        };
        self.store_view(status, None, None);
        self.exchange_worker.notify();
        true
    }

    fn retire_post_ui_definition(&self, slot: &mut Option<PostSession>) {
        if let Some(current) = slot.as_mut() {
            // Give even an A→B→A edge a new request. The exact old response expires
            // normally; the control thread never performs file work or borrows an old epoch.
            current.request_id = Uuid::new_v4();
            current.state_epoch_samples = None;
            current.last_renewed = None;
            current.last_renewal_attempt = None;
            current.started_at = None;
            current.last_presented_at = None;
            current.last_presented_end_samples = None;
            current.spectrum_wrap = None;
            current.spectrum_first_lap = None;
            current.post_spectrum_receipt = None;
            current.perceptual_clock_wait = None;
            current.spectrum_pair_clock_seen = false;
        }
        let _ = self.runtime.set_perceptual_state_epoch(None);
    }

    /// UI/control thread only. The guard is the same one the channel edge holds: a tick that
    /// cloned FULL frames before this edge can no longer publish them after it.
    pub fn set_post_spectrum_scope(&self, scope: SpectrumScope) -> bool {
        let mut session = match self.post_session.lock() {
            Ok(session) => session,
            Err(poisoned) => poisoned.into_inner(),
        };
        if self.runtime.spectrum_scope() == scope {
            return true;
        }
        if session.is_none() && self.post_visible() {
            *session = Some(self.new_post_session());
        }
        if !self.runtime.set_spectrum_scope(scope) {
            return false;
        }
        // The session ends here rather than at the next tick: one that cloned it before this edge
        // carries the old id, and PRE answers only the new one, even after FULL, LOW, FULL again.
        if let Some(session) = session.as_mut() {
            session.request_id = Uuid::new_v4();
            session.last_renewed = None;
            session.last_renewal_attempt = None;
            session.started_at = None;
            session.spectrum_pair_clock_seen = false;
            session.last_presented_at = None;
            session.last_presented_end_samples = None;
        }
        let status = if self.post_visible() {
            SpectrumViewStatus::WarmingUp
        } else {
            SpectrumViewStatus::Hidden
        };
        self.store_view(status, None, None);
        self.exchange_worker.notify();
        true
    }

    pub fn shutdown(&self) {
        {
            let _session = self.post_session.lock().unwrap_or_else(|e| e.into_inner());
            self.update_post_visibility(false);
        }
        self.exchange_worker.shutdown_and_join();
        {
            let mut post_session = match self.post_session.lock() {
                Ok(session) => session,
                Err(poisoned) => poisoned.into_inner(),
            };
            let _ = post_session.take();
        }
        {
            let mut pre_session = match self.pre_session.lock() {
                Ok(session) => session,
                Err(poisoned) => poisoned.into_inner(),
            };
            let _ = pre_session.take();
        }
        // The normal close edge already stopped its runtime and request renewal.
        // If Windows is retaining that filesystem operation, teardown must not start another
        // blocking read/remove. Retired requests expire after their existing bounded lease;
        // exact-ID readers never lend their retained snapshots to a successor.
        self.disable_analysis_runtimes();
        self.release_analysis_lease();
    }

    pub(super) fn new_post_session(&self) -> PostSession {
        PostSession {
            request_id: Uuid::new_v4(),
            authority_revision: self.pair_authority_revision.load(Ordering::Acquire),
            attack_origin: self
                .attack_pair_authority
                .lock()
                .ok()
                .and_then(|origin| origin.clone()),
            target: None,
            last_renewed: None,
            last_renewal_attempt: None,
            started_at: None,
            last_presented_at: None,
            last_presented_end_samples: None,
            post_spectrum_receipt: None,
            spectrum_pair_clock_seen: false,
            perceptual_clock_wait: None,
            spectrum_wrap: None,
            spectrum_first_lap: None,
            analysis_mode: self.runtime.analysis_mode(),
            channel_mode: self.runtime.channel_mode(),
            spectrum_scope: self.runtime.spectrum_scope(),
            state_epoch_samples: None,
        }
    }

    /// UI/control thread only. The band DRUM shows; the next request renewal carries it to PRE.
    pub fn set_post_attack_band(&self, band: Option<AttackBand>) {
        let index = band.map_or(0, AttackBand::index);
        if self.post_attack_band.swap(index, Ordering::AcqRel) != index {
            self.exchange_worker.notify();
        }
    }

    pub fn post_attack_band(&self) -> Option<AttackBand> {
        AttackBand::from_index(self.post_attack_band.load(Ordering::Acquire))
    }

    pub(super) fn sent_attack_band(&self) -> Option<AttackBand> {
        AttackBand::from_index(self.sent_attack_band.load(Ordering::Acquire))
    }

    pub(super) fn note_sent_attack_band(&self, band: Option<AttackBand>) {
        let index = band.map_or(0, AttackBand::index);
        if self.sent_attack_band.swap(index, Ordering::AcqRel) != index {
            let mut sent_at = match self.attack_band_sent_at.lock() {
                Ok(sent_at) => sent_at,
                Err(poisoned) => poisoned.into_inner(),
            };
            *sent_at = band.map(|_| self.clock_now());
        }
    }

    /// How long ago the request first carried the band it carries now.
    pub(super) fn attack_band_sent_for(&self, now: Instant) -> Option<Duration> {
        let sent_at = match self.attack_band_sent_at.lock() {
            Ok(sent_at) => *sent_at,
            Err(poisoned) => *poisoned.into_inner(),
        };
        sent_at.map(|sent_at| now.saturating_duration_since(sent_at))
    }

    pub(super) fn disable_analysis_runtimes(&self) {
        let _ = self.runtime.set_enabled(false);
        if let Some(runtime) = self.attack_runtime.as_ref() {
            let _ = runtime.set_enabled(false);
        }
    }

    /// Start the runtimes over for a new exchange session. Spectrum and Sharpness align their
    /// state with the other side per session, so they restart. ATTACK is measured on the absolute
    /// content grid on each side and a session only joins the two histories, so a running ATTACK
    /// run is kept: a pairing that drops for one tick (a transport stop, a restored latch) must not
    /// erase the HOLD view it is about to show again.
    pub(super) fn restart_session_runtimes(&self, mode: AnalysisViewMode) {
        if mode == AnalysisViewMode::Attack {
            let _ = self.runtime.set_enabled(false);
            return;
        }
        self.disable_analysis_runtimes();
        if mode == AnalysisViewMode::Perceptual {
            let _ = self.runtime.set_perceptual_state_epoch(None);
        }
    }

    pub(super) fn set_active_runtime_enabled(&self, mode: AnalysisViewMode, enabled: bool) -> bool {
        match mode {
            AnalysisViewMode::Attack => {
                let _ = self.runtime.set_enabled(false);
                self.attack_runtime
                    .as_ref()
                    .is_some_and(|runtime| runtime.set_enabled(enabled))
            }
            _ => {
                if let Some(runtime) = self.attack_runtime.as_ref() {
                    let _ = runtime.set_enabled(false);
                }
                self.runtime.set_enabled(enabled)
            }
        }
    }
}
