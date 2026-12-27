//! POST exchange for analyzers with no bound PRE.
use super::*;
use crate::spectrum_runtime::SpectrumHistoryRead;

impl SpectrumCoordinator {
    pub(super) fn post_unpaired_spectrum_tick(&self, generation: u64) -> bool {
        if !self.enable_unpaired_visible_runtime(generation, AnalysisViewMode::Spectrum) {
            return false;
        }
        self.with_visible_post_session(generation, |_| {
            if self.runtime.analysis_mode() != AnalysisViewMode::Spectrum
                || self.runtime.mid_side_enabled()
            {
                return false;
            }
            // Like M/S, the dedicated and fallback readers share this
            // nonwaiting POST guard. Read here so an earlier clone cannot
            // replace a newly rendered absolute frame from the same lap.
            let clock_token = self.runtime.analysis_clock_token();
            let (history, written_at) = match self.runtime.read_history_for_exchange() {
                SpectrumHistoryRead::Ready {
                    history,
                    written_at,
                    ..
                } => (history, written_at),
                SpectrumHistoryRead::Busy(_) => return true,
                _ => (SpectrumHistory::default(), None),
            };
            // Read and validate the same producer observation. Never clear a newer
            // clock or selection using a stale read of its predecessor.
            if self.runtime.analysis_clock_token() != clock_token {
                return false;
            }
            let live_lap = self.runtime.spectrum_transport_lap();
            let now = self.clock_now();
            let present = history.newest().is_some_and(|frame| {
                if frame.scope != SpectrumScope::Full {
                    return self.runtime.low_history_is_current(&history);
                }
                let fresh = written_at
                    .is_some_and(|at| now.saturating_duration_since(at) < PRESENTATION_HOLD);
                fresh
                    && (live_lap == 0
                        || history.transport_lap().is_some_and(|lap| {
                            lap == live_lap || lap.checked_add(1) == Some(live_lap)
                        }))
            });
            if present {
                self.store_unpaired_spectrum_view(&history, clock_token)
            } else {
                self.store_spectrum_view(SpectrumViewStatus::WarmingUp, None, None);
                true
            }
        })
        .unwrap_or(false)
    }

    pub(super) fn post_unpaired_attack_tick(&self, generation: u64) -> bool {
        if !self.enable_unpaired_visible_runtime(generation, AnalysisViewMode::Attack) {
            return false;
        }
        let post = self
            .attack_runtime
            .as_ref()
            .and_then(|runtime| runtime.try_history());
        self.with_visible_post_session(generation, |_| {
            if self.runtime.analysis_mode() != AnalysisViewMode::Attack {
                return false;
            }
            // Without a PRE there is no PRE onset to measure at.
            let band = self.attack_runtime.as_ref().and_then(|runtime| {
                runtime.request_band_anchors(runtime.band(), Vec::new());
                runtime.band()
            });
            self.store_attack_view(AttackPairViewSnapshot {
                status: SpectrumViewStatus::NoPair,
                pre: None,
                post,
                band,
                ..Default::default()
            });
            true
        })
        .unwrap_or(false)
    }

    fn enable_unpaired_visible_runtime(&self, generation: u64, mode: AnalysisViewMode) -> bool {
        let Some((enabled, retired)) = self.with_visible_post_session(generation, |slot| {
            if self.runtime.analysis_mode() != mode || self.runtime.mid_side_enabled() {
                return (false, None);
            }
            let retired = slot
                .take()
                .map(|session| (session.target, session.request_id));
            let enabled = self.set_active_runtime_enabled(mode, true);
            if !enabled {
                if mode == AnalysisViewMode::Spectrum {
                    self.store_spectrum_view(SpectrumViewStatus::Unavailable, None, None);
                } else {
                    self.store_attack_view(AttackPairViewSnapshot {
                        status: SpectrumViewStatus::Unavailable,
                        ..Default::default()
                    });
                }
            }
            (enabled, retired)
        }) else {
            return false;
        };
        if let Some((target, request_id)) = retired {
            cleanup_owned_request(target.as_ref(), request_id);
        }
        enabled
    }

    pub(super) fn retire_unpaired_post_session(&self, generation: u64) {
        let retired = self.with_visible_post_session(generation, |slot| {
            self.disable_analysis_runtimes();
            let session = slot.get_or_insert_with(|| self.new_post_session());
            let retired = (session.target.take(), session.request_id);
            session.last_renewed = None;
            session.last_renewal_attempt = None;
            session.started_at = None;
            session.spectrum_pair_clock_seen = false;
            session.last_presented_at = None;
            session.last_presented_end_samples = None;
            self.store_view(SpectrumViewStatus::NoPair, None, None);
            retired
        });
        if let Some((target, request_id)) = retired {
            cleanup_owned_request(target.as_ref(), request_id);
        }
    }
}
