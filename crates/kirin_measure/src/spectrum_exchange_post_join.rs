//! POST local observation and exact PRE/POST join have separate clock authority.
use super::{clock::first_pair_spectrum_gap_status, joining::store_joined_spectrum_at_boundary, *};
use crate::spectrum_runtime::{SpectrumClockKind, SpectrumHistoryRead};

#[path = "spectrum_exchange_post_join/local_busy.rs"]
mod local_busy;
#[path = "spectrum_exchange_post_join/rearm.rs"]
mod rearm;
use rearm::perceptual_clock_admission;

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
        self.join_post_view_with_read_boundaries(session, target, now, || {}, after_read)
    }

    pub(in crate::spectrum_exchange) fn join_post_view_with_read_boundaries(
        &self,
        session: &PostSession,
        target: &SpectrumTarget,
        now: Instant,
        after_clock: impl FnOnce(),
        after_read: impl FnOnce(),
    ) -> bool {
        let read_started_at = Instant::now();
        let had_pcm_before_read = self.runtime.spectrum_clock_was_observed();
        let clock_revision = self.runtime.spectrum_clock_revision();
        let stateful_token = self.runtime.analysis_clock_token();
        after_clock();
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
        let (perceptual_clock_wait, perceptual_clock_mismatch) = perceptual_clock_admission(
            perceptual_remote
                .as_ref()
                .map(|snapshot| snapshot.clock_kind),
            perceptual_clock_kind,
        );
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
            current.target.as_ref() == Some(target)
                && self.post_definition_is_current(current, session)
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
        // A caller's earlier tick time is not evidence that the receipt is fresh.
        let now = if session.analysis_mode == AnalysisViewMode::Spectrum {
            now.max(self.clock_now())
        } else {
            now
        };
        let started = *current.started_at.get_or_insert(now);
        let spectrum_mode = session.analysis_mode == AnalysisViewMode::Spectrum;
        let observed_pcm = spectrum_mode && self.runtime.spectrum_clock_was_observed();
        let live_kind = self.runtime.spectrum_clock_kind();
        let clock_lost = spectrum_mode
            && (observed_pcm
                || current.spectrum_pair_clock_seen
                || self.runtime.local_render_spectrum_was_withdrawn())
            && live_kind.is_none();
        let first_pcm_during_read = observed_pcm
            && !current.spectrum_pair_clock_seen
            && !had_pcm_before_read
            && live_kind.is_some()
            && (spectrum_clock_kind.is_none()
                || !self.runtime.spectrum_clock_is_current(clock_revision)
                || self.runtime.analysis_clock_token() != stateful_token);
        if spectrum_mode {
            current.spectrum_pair_clock_seen |= observed_pcm
                || (spectrum_clock_kind.is_some()
                    && self.runtime.analysis_clock_token() == stateful_token
                    && self.runtime.spectrum_clock_is_current(clock_revision));
        }
        let local_low_wait = clock_lost
            && current.spectrum_scope == SpectrumScope::Low
            && self.runtime.spectrum_window_short()
            && self.runtime.analysis_clock_token() == stateful_token
            && self.runtime.spectrum_clock_is_current(clock_revision)
            && self.runtime.current_local_render_spectrum_observation();
        let spectrum_gap = first_pair_spectrum_gap_status(
            started,
            now,
            current.spectrum_pair_clock_seen && !first_pcm_during_read,
            clock_mismatch || (clock_lost && !local_low_wait),
            self.spectrum_gap_status(),
        );
        let order_only = Some(PostSpectrumReceipt {
            // Fence earlier reads without extending the aperture.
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
            current.spectrum_first_lap = None;
            current.last_presented_at = None;
            current.last_presented_end_samples = None;
            current.post_spectrum_receipt = order_only;
            if spectrum_mode {
                self.store_spectrum_view(spectrum_gap, None, None);
            } else {
                self.store_view(SpectrumViewStatus::WarmingUp, None, None);
            }
            return false;
        }
        if clock_lost || clock_mismatch {
            current.spectrum_first_lap = None;
        }
        if clock_lost {
            let local = spectrum_local.as_ref().filter(|history| {
                local_busy::is_fresh_local(self, history, receipt, stateful_token, now)
            });
            current.last_presented_at = None;
            current.last_presented_end_samples = None;
            if local_busy::retain(
                self,
                current,
                busy,
                read_started_at,
                clock_revision,
                stateful_token,
                now,
                spectrum_gap,
            ) {
                return true;
            }
            current.post_spectrum_receipt = receipt.filter(|_| local.is_some()).or(order_only);
            self.store_spectrum_view(
                spectrum_gap,
                None,
                local.map(|history| (history, stateful_token)),
            );
            return true;
        }
        if session.analysis_mode == AnalysisViewMode::Spectrum
            && (!self.runtime.spectrum_clock_is_current(clock_revision)
                || self.post_spectrum_clock_revision.load(Ordering::Acquire) != clock_revision)
        {
            current.last_presented_at = None;
            current.last_presented_end_samples = None;
            current.post_spectrum_receipt = order_only;
            current.spectrum_first_lap = None;
            self.reset_spectrum_clock_view(self.runtime.spectrum_clock_revision(), spectrum_gap);
            if !self.runtime.spectrum_clock_is_current(clock_revision) {
                return false;
            }
        }
        // A new POST clock can leave PRE waiting under the old request.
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
                    if self.retain_post_spectrum_on_busy(previous, spectrum_gap) {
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
                self.store_spectrum_view(spectrum_gap, None, None);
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
                let (post, pre) = (spectrum_local.as_ref(), spectrum_remote.as_ref());
                match spectrum_handover(current, post_clock_rebuilt, post, pre) {
                    SpectrumHandover::Keep => {}
                    SpectrumHandover::FreshPair => {
                        fresh_boundary = true;
                        current.last_presented_at = None;
                        current.last_presented_end_samples = None;
                        current.spectrum_wrap = None;
                        current.spectrum_first_lap = None;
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
            self.store_spectrum_view(
                spectrum_gap,
                None,
                spectrum_local
                    .as_ref()
                    .map(|history| (history, stateful_token)),
            );
            return true;
        }
        if session.analysis_mode == AnalysisViewMode::Perceptual {
            // Use the current exact request to classify a proved clock mismatch before a
            // local missed-aperture rearm can replace it and hide the incompatible clocks.
            if self.runtime.analysis_clock_token() != stateful_token {
                current.last_presented_at = None;
                current.last_presented_end_samples = None;
                self.store_view(SpectrumViewStatus::WarmingUp, None, None);
                return false;
            }
            if perceptual_clock_wait {
                // There is an exact PRE; this POST hasn't observed a clock yet.
                // The first actual local clock must classify that same request
                // before a queued rearm is allowed to replace it.
                current.last_presented_at = None;
                current.last_presented_end_samples = None;
                current.post_spectrum_receipt = order_only;
                // The gap belongs to this exact request, not the earlier request or a renew tick.
                let wait_started = match current.perceptual_clock_wait {
                    Some((request, started)) if request == session.request_id => started,
                    _ => {
                        current.perceptual_clock_wait = Some((session.request_id, now));
                        now
                    }
                };
                // Reuse the existing 2 s display budget (four file renewals).
                // This status does not consume re-arm, grant a pair, or publish values.
                if now.saturating_duration_since(wait_started) >= WARMUP_LIMIT {
                    self.store_perceptual_view(
                        SpectrumViewStatus::Unavailable,
                        &[],
                        stateful_token,
                    );
                } else {
                    self.store_view(SpectrumViewStatus::WarmingUp, None, None);
                }
                return true;
            }
            current.perceptual_clock_wait = None;
            if perceptual_clock_mismatch {
                current.last_presented_at = None;
                current.last_presented_end_samples = None;
                self.store_perceptual_view(SpectrumViewStatus::Unavailable, &[], stateful_token);
                return true;
            }
            if self.runtime.take_perceptual_rearm_required() {
                // Preserve the ordinary local restart under the exact session lock. A
                // same-clock PCM gap still needs a fresh request; it is not a clock mismatch.
                self.restart_session_runtimes(AnalysisViewMode::Perceptual);
                self.reset_perceptual_request(current);
                drop(slot);
                cleanup_owned_request(Some(target), session.request_id);
                return true;
            }
            if session.state_epoch_samples.is_none() {
                // The pending witness may have gone away while reading this request.
                // Without an epoch, this recovery-only path must not publish a paired result.
                return true;
            }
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
        // Pair generation can be changed by IO independently of this session lock.
        // Do not use a completed read to renew or publish a retired comparison.
        if !self.post_definition_is_current(current, session) {
            return false;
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
                stateful_token,
            ),
            AnalysisViewMode::Attack => {
                store_joined_attack(self, current, now, attack_local, attack_remote)
            }
            AnalysisViewMode::Absolute => {}
        }
        true
    }
}

#[cfg(test)]
#[path = "spectrum_exchange_first_pair_gap_tests.rs"]
mod first_pair_gap_tests;
