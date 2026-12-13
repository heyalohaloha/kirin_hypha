//! POST local observation and exact PRE/POST join have separate clock authority.
use super::{joining::store_joined_spectrum_at_boundary, *};
use crate::spectrum_runtime::SpectrumHistoryRead;

impl SpectrumCoordinator {
    pub(super) fn join_post_view(
        &self,
        session: &PostSession,
        target: &SpectrumTarget,
        now: Instant,
    ) -> bool {
        self.join_post_view_after_read(session, target, now, || {})
    }

    pub(in crate::spectrum_exchange) fn join_post_view_after_read(
        &self,
        session: &PostSession,
        target: &SpectrumTarget,
        now: Instant,
        after_read: impl FnOnce(),
    ) -> bool {
        let read_started_at = Instant::now();
        let clock_revision = self.runtime.spectrum_clock_revision();
        let stateful_token = self.runtime.analysis_clock_token();
        let mut spectrum_observation = (session.analysis_mode == AnalysisViewMode::Spectrum)
            .then(|| self.runtime.read_history_for_exchange());
        let spectrum_clock_kind = match &spectrum_observation {
            Some(SpectrumHistoryRead::Ready { clock, .. }) => *clock,
            _ => self.runtime.spectrum_clock_kind(),
        };
        let perceptual_observation = (session.analysis_mode == AnalysisViewMode::Perceptual)
            .then(|| self.runtime.try_perceptual_history_with_clock())
            .flatten();
        let perceptual_clock_kind = perceptual_observation
            .as_ref()
            .map(|(_, kind)| *kind)
            .or_else(|| self.runtime.spectrum_clock_kind());
        let perceptual_local = perceptual_observation.map(|(history, _)| history);
        let attack_local = (session.analysis_mode == AnalysisViewMode::Attack)
            .then(|| {
                self.attack_runtime
                    .as_ref()
                    .and_then(|runtime| runtime.try_history())
            })
            .flatten();
        let spectrum_remote = (session.analysis_mode == AnalysisViewMode::Spectrum
            && spectrum_clock_kind.is_some())
        .then(|| read_snapshot(&target.instance_dir))
        .flatten()
        .filter(|snapshot| snapshot.request_id == session.request_id);
        let clock_mismatch = spectrum_remote
            .as_ref()
            .is_some_and(|snapshot| Some(snapshot.clock_kind) != spectrum_clock_kind);
        let legacy_spectrum_peer = spectrum_remote
            .as_ref()
            .is_some_and(|snapshot| snapshot.history.lap_origin().is_none());
        let spectrum_remote = spectrum_remote
            .filter(|snapshot| Some(snapshot.clock_kind) == spectrum_clock_kind)
            .map(|snapshot| snapshot.history);
        let perceptual_remote = (session.analysis_mode == AnalysisViewMode::Perceptual)
            .then(|| read_perceptual_snapshot(&target.instance_dir))
            .flatten()
            .filter(|snapshot| snapshot.request_id == session.request_id);
        let perceptual_clock_mismatch = perceptual_remote
            .as_ref()
            .is_some_and(|snapshot| Some(snapshot.clock_kind) != perceptual_clock_kind);
        let perceptual_remote = perceptual_remote
            .filter(|snapshot| Some(snapshot.clock_kind) == perceptual_clock_kind)
            .map(|snapshot| snapshot.history);
        let attack_remote = (session.analysis_mode == AnalysisViewMode::Attack)
            .then(|| read_attack_snapshot(&target.instance_dir))
            .flatten()
            .filter(|snapshot| snapshot.request_id == session.request_id)
            .map(|snapshot| {
                (
                    snapshot.history,
                    snapshot.band_results,
                    snapshot.observations,
                )
            });
        after_read();
        // The spectrum worker can finish publishing while we read PRE. Try once
        // more without waiting. A different stream must never inherit this read.
        if let Some(SpectrumHistoryRead::Busy(expected)) = &spectrum_observation {
            let retry = self.runtime.read_history_for_exchange();
            if let SpectrumHistoryRead::Ready {
                identity,
                clock,
                written_at: Some(at),
                ..
            } = &retry
            {
                let age = now.max(self.clock_now()).saturating_duration_since(*at);
                if identity == expected && *clock == spectrum_clock_kind && age < PRESENTATION_HOLD
                {
                    spectrum_observation = Some(retry);
                }
            }
        }
        let (spectrum_local, receipt, busy) = match spectrum_observation {
            Some(SpectrumHistoryRead::Ready {
                history,
                identity,
                written_at,
                ..
            }) => {
                let receipt = history.newest().zip(written_at).map(|(frame, written_at)| {
                    PostSpectrumReceipt {
                        read_started_at,
                        window: Some(PostSpectrumWindow {
                            identity,
                            clock_revision,
                            end_samples: frame.presentation_end_samples,
                            written_at,
                            valid: true,
                        }),
                    }
                });
                (Some(history), receipt, None)
            }
            Some(SpectrumHistoryRead::Busy(identity)) => (None, None, Some(identity)),
            _ => (None, None, None),
        };
        let mut slot = match self.post_session.try_lock() {
            Ok(slot) => slot,
            Err(TryLockError::WouldBlock) => return false,
            Err(TryLockError::Poisoned(poisoned)) => poisoned.into_inner(),
        };
        let Some(current) = slot.as_mut().filter(|current| {
            self.post_visible()
                && current.authority_revision == session.authority_revision
                && current.attack_origin == session.attack_origin
                && current.request_id == session.request_id
                && current.target.as_ref() == Some(target)
                && current.analysis_mode == session.analysis_mode
                && current.channel_mode == session.channel_mode
                && current.spectrum_scope == session.spectrum_scope
                && self.runtime.spectrum_scope() == session.spectrum_scope
                && current.state_epoch_samples == session.state_epoch_samples
        }) else {
            return false;
        };
        // Once this same request admitted a later read, an older or
        // indistinguishable one cannot change the view, even on busy/clock loss.
        if current.post_spectrum_receipt.is_some_and(|latest| {
            read_started_at <= latest.read_started_at
                || receipt
                    .and_then(|read| read.window)
                    .zip(latest.window)
                    .is_some_and(|(read, prior)| {
                        read.identity == prior.identity
                            && read.clock_revision == prior.clock_revision
                            && read.written_at < prior.written_at
                    })
        }) {
            return true;
        }
        // The PRE file read and the session recheck can cross a FULL lease.
        // A caller's earlier tick time is not evidence that the receipt is fresh.
        let now = if session.analysis_mode == AnalysisViewMode::Spectrum {
            now.max(self.clock_now())
        } else {
            now
        };
        if current.started_at.is_none() {
            current.started_at = Some(now);
        }
        // Absolute display authority can expire without forgetting which
        // read this same request most recently admitted.
        let order_only = Some(PostSpectrumReceipt {
            // Even the first new invalidation excludes an older in-flight read;
            // missing PCM is not a synthetic window or a valid lease.
            read_started_at,
            window: current
                .post_spectrum_receipt
                .and_then(|latest| latest.window)
                .map(|mut window| {
                    window.valid = false;
                    window
                }),
        });
        let uses_stateful_clock = matches!(
            spectrum_clock_kind.or(perceptual_clock_kind),
            Some(
                crate::spectrum_runtime::SpectrumClockKind::AaxEngine
                    | crate::spectrum_runtime::SpectrumClockKind::Vst3Content
                    | crate::spectrum_runtime::SpectrumClockKind::AudioUnitRender
            )
        );
        if uses_stateful_clock && self.runtime.analysis_clock_token() != stateful_token {
            // A local/remote read spanning a drop cannot publish or renew a
            // receipt, even when the source is now classified as unknown.
            current.last_presented_at = None;
            current.last_presented_end_samples = None;
            current.post_spectrum_receipt = order_only;
            self.store_view(SpectrumViewStatus::WarmingUp, None, None);
            return false;
        }
        if session.analysis_mode == AnalysisViewMode::Spectrum
            && (!self.runtime.spectrum_clock_is_current(clock_revision)
                || self.post_spectrum_clock_revision.load(Ordering::Acquire) != clock_revision)
        {
            current.last_presented_at = None;
            current.last_presented_end_samples = None;
            current.post_spectrum_receipt = order_only;
            self.reset_spectrum_clock_view(self.runtime.spectrum_clock_revision());
            if !self.runtime.spectrum_clock_is_current(clock_revision) {
                return false;
            }
        }
        // A newly proved local clock revision can leave the still-published
        // PRE waiting under the old request. Re-arm once from the newly
        // observed window, instead of waiting for both old-request regions
        // to happen to publish under the new clock.
        let post_clock_rebuilt = receipt
            .and_then(|read| read.window)
            .zip(order_only.and_then(|read| read.window))
            .is_some_and(|(new, old)| new.clock_revision != old.clock_revision);
        let mut fresh_boundary = false;
        if legacy_spectrum_peer {
            // 05 and 06 never renew the displayed pair. The last admitted
            // modern anchor is ordering/provenance only; an intervening old
            // payload must not turn the next modern read into a new first pair.
            current.last_presented_at = None;
            let live_lap = self.runtime.spectrum_transport_lap();
            let local = spectrum_local.as_ref().filter(|history| {
                self.runtime.analysis_clock_token() == stateful_token
                    && self.runtime.low_history_is_current(history)
                    && history.newest().is_some_and(|frame| {
                        frame.scope != SpectrumScope::Full
                            || (receipt.and_then(|read| read.window).is_some_and(|window| {
                                now.saturating_duration_since(window.written_at) < PRESENTATION_HOLD
                            }) && (live_lap == 0
                                || history.transport_lap().is_some_and(|lap| {
                                    lap == live_lap || lap.checked_add(1) == Some(live_lap)
                                })))
                    })
            });
            current.post_spectrum_receipt = receipt.filter(|_| local.is_some()).or(order_only);
            return if let Some(history) = local {
                self.store_unpaired_spectrum_view(history, stateful_token)
            } else {
                self.store_spectrum_view(SpectrumViewStatus::Unavailable, None, None);
                true
            };
        }
        if session.analysis_mode == AnalysisViewMode::Spectrum {
            if let Some(identity) = busy {
                if let Some(previous) = current
                    .post_spectrum_receipt
                    .and_then(|receipt| receipt.window)
                    .filter(|window| {
                        window.valid
                            && window.identity == identity
                            && window.clock_revision == clock_revision
                            && now.saturating_duration_since(window.written_at) < PRESENTATION_HOLD
                            && self.runtime.analysis_clock_token() == stateful_token
                    })
                {
                    // The cached POST is a local fact. A missed read cannot renew an exact
                    // comparison, or keep its Delta alive across an unproven transport tick.
                    if self.retain_post_spectrum_on_busy(previous) {
                        current.last_presented_at = None;
                        current.post_spectrum_receipt = Some(PostSpectrumReceipt {
                            // The view ordering advances, not the PCM/lease timestamp.
                            read_started_at,
                            window: Some(previous),
                        });
                        return true;
                    }
                }
                // Keep the rollback boundary even when there is no safe POST trace to keep.
                current.last_presented_at = None;
                current.post_spectrum_receipt = order_only;
                self.store_spectrum_view(self.spectrum_gap_status(), None, None);
                return true;
            }
            current.post_spectrum_receipt = receipt.or(order_only);
            if !clock_mismatch
                && spectrum_clock_kind.is_some()
                && self.runtime.analysis_clock_token() == stateful_token
                && self.runtime.spectrum_clock_is_current(clock_revision)
                && self.pair_authority_revision.load(Ordering::Acquire)
                    == current.authority_revision
            {
                use crate::spectrum_exchange::joining::{spectrum_handover, SpectrumHandover};
                match spectrum_handover(
                    current,
                    post_clock_rebuilt,
                    spectrum_local.as_ref(),
                    spectrum_remote.as_ref(),
                ) {
                    SpectrumHandover::Keep => {}
                    SpectrumHandover::FreshPair => {
                        fresh_boundary = true;
                        current.last_presented_at = None;
                        current.last_presented_end_samples = None;
                        current.spectrum_wrap = None;
                    }
                    SpectrumHandover::Rearm => {
                        self.rearm_joined_spectrum_request(current);
                        return true;
                    }
                }
            }
        }
        if session.analysis_mode == AnalysisViewMode::Spectrum
            && (spectrum_clock_kind.is_none() || clock_mismatch)
        {
            // An old exact fact's lease cannot cross incompatible coordinate meanings.
            current.last_presented_at = None;
            current.last_presented_end_samples = None;
            let status = if clock_mismatch {
                // Two known, different coordinate meanings cannot become
                // comparable by waiting for another window of the same kinds.
                SpectrumViewStatus::Unavailable
            } else {
                self.spectrum_gap_status()
            };
            self.store_spectrum_view(status, None, spectrum_local.as_ref());
            return true;
        }
        if session.analysis_mode == AnalysisViewMode::Perceptual && perceptual_clock_mismatch {
            current.last_presented_at = None;
            current.last_presented_end_samples = None;
            self.store_perceptual_view(SpectrumViewStatus::Unavailable, &[]);
            return true;
        }
        if uses_stateful_clock && self.runtime.analysis_clock_token() != stateful_token {
            // A live change after the earlier admission check is different
            // from a prior published view whose stamp needs to be replaced.
            current.last_presented_at = None;
            current.last_presented_end_samples = None;
            current.post_spectrum_receipt = order_only;
            self.store_view(SpectrumViewStatus::WarmingUp, None, None);
            return false;
        }
        if uses_stateful_clock && self.stateful_clock_token() != stateful_token {
            current.last_presented_at = None;
            current.last_presented_end_samples = None;
            self.store_view(SpectrumViewStatus::WarmingUp, None, None);
        }
        match session.analysis_mode {
            AnalysisViewMode::Spectrum => store_joined_spectrum_at_boundary(
                self,
                current,
                now,
                spectrum_local.as_ref(),
                spectrum_remote.as_ref(),
                fresh_boundary,
                stateful_token,
            ),
            AnalysisViewMode::Perceptual => store_joined_perceptual(
                self,
                current,
                now,
                perceptual_local.as_ref(),
                perceptual_remote.as_ref(),
            ),
            AnalysisViewMode::Attack => {
                store_joined_attack(self, current, now, attack_local, attack_remote)
            }
            AnalysisViewMode::Absolute => {}
        }
        if session.analysis_mode == AnalysisViewMode::Perceptual {
            self.stamp_stateful_clock(stateful_token);
        }
        true
    }

    // Caller holds the same live POST session lock. No old receipt crosses
    // the new request ID, and no re-arm by itself produces a difference.
    fn rearm_joined_spectrum_request(&self, current: &mut PostSession) {
        self.restart_session_runtimes(AnalysisViewMode::Spectrum);
        current.request_id = Uuid::new_v4();
        current.last_renewed = None;
        current.last_renewal_attempt = None;
        current.started_at = None;
        current.last_presented_at = None;
        current.last_presented_end_samples = None;
        current.post_spectrum_receipt = None;
        current.spectrum_wrap = None;
        self.store_spectrum_view(SpectrumViewStatus::WarmingUp, None, None);
    }
}
