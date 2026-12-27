//! POST exchange tick with filesystem operations kept outside the session lock.
//!
//! Windows filter drivers may delay a tiny atomic rename for seconds. The exact session remains
//! available while that operation is pending, allowing the stable 10 Hz IO path to publish the
//! same request and keep the factual PRE/POST exchange alive.

use std::{
    sync::{MutexGuard, TryLockError},
    time::Instant,
};

use super::*;
#[path = "spectrum_exchange_post/post_session.rs"]
mod post_session;
use post_session::PreparedPostSession;
#[path = "spectrum_exchange_post/unpaired.rs"]
mod unpaired;

#[cfg(test)]
#[path = "spectrum_exchange_epoch_transaction_tests.rs"]
mod epoch_tests;
#[cfg(test)]
#[path = "spectrum_exchange_perceptual_clock_gap_tests.rs"]
mod perceptual_clock_gap_tests;
#[cfg(test)]
#[path = "spectrum_exchange_perceptual_clock_wait_tests.rs"]
mod perceptual_clock_wait_tests;
#[path = "spectrum_exchange_post_join.rs"]
mod post_join;

/// The name a POST without a pair holds an analysis slot under: what its own name field shows when no
/// name is given (the first 8 characters of its instance id), so a waiting analysis view can say who
/// uses the slots. Never empty.
pub(crate) fn unpaired_post_owner_label(post_instance_id: &str) -> String {
    let id: String = post_instance_id.chars().take(8).collect();
    if id.is_empty() {
        "POST".to_string()
    } else {
        format!("POST {id}")
    }
}

/// What a request still waiting for PRE says. The nil id marks this wait apart from the join's
/// wait for a first local clock, which is keyed by its request.
fn arming_status(session: &mut PostSession, now: Instant) -> SpectrumViewStatus {
    let since = match session.perceptual_clock_wait {
        Some((key, since)) if key.is_nil() => since,
        _ => now,
    };
    session.perceptual_clock_wait = Some((Uuid::nil(), since));
    if now.saturating_duration_since(since) >= WARMUP_LIMIT {
        SpectrumViewStatus::Unavailable
    } else {
        SpectrumViewStatus::WarmingUp
    }
}

impl SpectrumCoordinator {
    #[cfg(test)]
    pub(crate) fn post_tick_for_owner(
        &self,
        post_instance_id: &str,
        target: Option<SpectrumTarget>,
        owner_name: &str,
    ) -> bool {
        let bound_revision = self.pair_authority_revision.load(Ordering::Acquire);
        self.post_tick_for_bound_owner(post_instance_id, target, bound_revision, owner_name)
    }

    pub(crate) fn post_tick_for_bound_owner(
        &self,
        post_instance_id: &str,
        target: Option<SpectrumTarget>,
        bound_revision: u64,
        owner_name: &str,
    ) -> bool {
        if self.pair_authority_revision.load(Ordering::Acquire) != bound_revision {
            return false;
        }
        let Some(generation) = self.visible_post_generation() else {
            self.retire_hidden_post_session();
            return false;
        };
        let unpaired;
        let owner_name = if owner_name.trim().is_empty() {
            unpaired = unpaired_post_owner_label(post_instance_id);
            unpaired.as_str()
        } else {
            owner_name
        };
        match self.admit_visible_analysis_lease(generation, owner_name) {
            Ok(Some(true)) => {}
            Ok(Some(false)) => {
                self.with_visible_post_session(generation, |_| {
                    self.disable_analysis_runtimes();
                    let (names, occupied) = self.observed_analysis_slots();
                    self.store_analysis_in_use(names, occupied);
                });
                return false;
            }
            Ok(None) => return false,
            Err(_) => {
                self.with_visible_post_session(generation, |_| {
                    self.disable_analysis_runtimes();
                    self.store_view(SpectrumViewStatus::Unavailable, None, None);
                });
                return false;
            }
        }
        if self.runtime.mid_side_enabled() {
            return self.post_mid_side_tick(generation);
        }
        if self.runtime.analysis_mode() == AnalysisViewMode::Absolute {
            return self.post_absolute_tick(generation);
        }
        let analysis_mode = self.runtime.analysis_mode();
        if analysis_mode == AnalysisViewMode::Spectrum && target.is_none() {
            return self.post_unpaired_spectrum_tick(generation);
        }
        if analysis_mode == AnalysisViewMode::Attack && target.is_none() {
            return self.post_unpaired_attack_tick(generation);
        }
        let Some(target) = target else {
            self.retire_unpaired_post_session(generation);
            return false;
        };

        let channel_mode = self.runtime.channel_mode();
        let spectrum_scope = self.runtime.spectrum_scope();
        let now = self.clock_now();
        let Some(prepared) = self.prepare_post_session(
            generation,
            (bound_revision, &target),
            analysis_mode,
            channel_mode,
            spectrum_scope,
            now,
        ) else {
            return false;
        };
        let PreparedPostSession {
            session,
            renewal,
            retired,
        } = prepared;
        if let Some((retired_target, retired_id)) = retired {
            cleanup_owned_request(retired_target.as_ref(), retired_id);
        }
        if renewal && !self.publish_post_request(&session, post_instance_id, &target) {
            return false;
        }
        if !self.post_session_is_current(&session) {
            self.cleanup_retired_post_request(&session);
            return false;
        }
        if self.enable_current_post_runtime(&session) != Some(true) {
            self.cleanup_retired_post_request(&session);
            return false;
        }
        if analysis_mode == AnalysisViewMode::Perceptual {
            if session.state_epoch_samples.is_none() {
                // A drop before the first epoch must also reach the exact-request check.
                // Only its locked transaction may consume the witness or replace this request.
                if self.runtime.perceptual_rearm_pending() {
                    return self.join_post_view(&session, &target, now);
                }
                return self.arm_perceptual_session(&session, post_instance_id, &target, now);
            }
            // PRE can lose its clock independently. An armed POST must serve that exact
            // owner's request for a new epoch instead of renewing the retired one forever.
            if read_ready(&target.instance_dir).is_some_and(|ready| {
                ready.matches(
                    session.request_id,
                    &target.pre_instance_id,
                    self.sample_rate,
                    self.clock_unix_ms(),
                ) && ready.rearm_required()
            }) {
                return self.rotate_perceptual_request(&session);
            }
        }
        self.join_post_view(&session, &target, now)
    }

    fn post_absolute_tick(&self, generation: u64) -> bool {
        let Some((enabled, retired)) = self.with_visible_post_session(generation, |slot| {
            if self.runtime.analysis_mode() != AnalysisViewMode::Absolute {
                return (false, None);
            }
            let retired = if slot
                .as_ref()
                .is_none_or(|session| session.analysis_mode != AnalysisViewMode::Absolute)
            {
                let retired = slot
                    .take()
                    .map(|session| (session.target, session.request_id));
                let mut session = self.new_post_session();
                session.analysis_mode = AnalysisViewMode::Absolute;
                *slot = Some(session);
                retired
            } else {
                None
            };
            let enabled = self.runtime.set_enabled(true);
            if !enabled {
                self.store_absolute_view(SpectrumViewStatus::Unavailable, Default::default(), None);
            }
            (enabled, retired)
        }) else {
            return false;
        };
        if let Some((target, request_id)) = retired {
            cleanup_owned_request(target.as_ref(), request_id);
        }
        if !enabled {
            return false;
        }
        let token = self.runtime.analysis_clock_token();
        self.with_visible_post_session(generation, |_| {
            if self.runtime.analysis_mode() != AnalysisViewMode::Absolute {
                return false;
            }
            self.runtime
                .publish_absolute_history(self.clock_now(), |history| {
                    let status = if history.newest().is_some() {
                        SpectrumViewStatus::Active
                    } else {
                        SpectrumViewStatus::WarmingUp
                    };
                    self.store_absolute_view(status, history, Some(token))
                })
        })
        .unwrap_or(false)
    }

    fn prepare_post_session(
        &self,
        generation: u64,
        (bound_revision, target): (u64, &SpectrumTarget),
        analysis_mode: AnalysisViewMode,
        channel_mode: SpectrumChannelMode,
        spectrum_scope: SpectrumScope,
        now: Instant,
    ) -> Option<PreparedPostSession> {
        let mut slot = self.try_post_session()?;
        if self.visible_post_generation() != Some(generation)
            || self.runtime.analysis_mode() != analysis_mode
            || self.runtime.channel_mode() != channel_mode
            || self.runtime.spectrum_scope() != spectrum_scope
        {
            return None;
        }
        let origin = self.attack_pair_authority.try_lock().ok()?.clone();
        // A new selection may have arrived since the worker copied its endpoint.
        let authority = self.pair_authority_revision.load(Ordering::Acquire);
        if bound_revision != authority {
            return None;
        }
        let session = slot.get_or_insert_with(|| self.new_post_session());
        let definition_changed = session.authority_revision != authority
            || session.attack_origin != origin
            || session.target.as_ref() != Some(target)
            || session.analysis_mode != analysis_mode
            || session.channel_mode != channel_mode
            || session.spectrum_scope != spectrum_scope;
        // A band change is not a new definition: the session keeps its request id and its
        // history, and the next renewal tells PRE the band.
        if self.post_attack_band() != self.sent_attack_band() {
            session.last_renewed = None;
        }
        let mut retired = None;
        if definition_changed {
            // Session identity and its runtime reset form one non-RT transaction. A rescue
            // tick must not reset the epoch committed by another tick after this lock ends.
            self.restart_session_runtimes(analysis_mode);
            retired = Some((session.target.clone(), session.request_id));
            session.request_id = Uuid::new_v4();
            session.authority_revision = authority;
            session.attack_origin = origin;
            session.target = Some(target.clone());
            session.last_renewed = None;
            session.last_renewal_attempt = None;
            session.started_at = None;
            session.last_presented_at = None;
            session.last_presented_end_samples = None;
            session.spectrum_wrap = None;
            session.spectrum_first_lap = None;
            session.post_spectrum_receipt = None;
            session.spectrum_pair_clock_seen = false;
            session.perceptual_clock_wait = None;
            session.analysis_mode = analysis_mode;
            session.channel_mode = channel_mode;
            session.spectrum_scope = spectrum_scope;
            session.state_epoch_samples = None;
        }
        let renewal_due = session
            .last_renewed
            .is_none_or(|last| now.duration_since(last) >= REQUEST_RENEW_INTERVAL);
        let retry_available = session
            .last_renewal_attempt
            .is_none_or(|attempt| now.duration_since(attempt) >= REQUEST_RENEW_INTERVAL);
        let renewal = renewal_due && retry_available;
        if renewal {
            session.last_renewal_attempt = Some(now);
        }
        Some(PreparedPostSession {
            session: session.clone(),
            renewal,
            retired,
        })
    }

    fn arm_perceptual_session(
        &self,
        session: &PostSession,
        post_instance_id: &str,
        target: &SpectrumTarget,
        now: Instant,
    ) -> bool {
        self.arm_perceptual_session_observed(session, post_instance_id, target, now, |_| {})
    }

    fn arm_perceptual_session_observed(
        &self,
        session: &PostSession,
        post_instance_id: &str,
        target: &SpectrumTarget,
        now: Instant,
        after_epoch: impl FnOnce(i64),
    ) -> bool {
        let ready = read_ready(&target.instance_dir).filter(|ready| {
            ready.matches(
                session.request_id,
                &target.pre_instance_id,
                self.sample_rate,
                self.clock_unix_ms(),
            )
        });
        if ready.as_ref().is_some_and(AnalysisReady::rearm_required) {
            let retired = self.rotate_perceptual_request(session);
            if retired {
                cleanup_owned_request(Some(target), session.request_id);
            }
            return retired;
        }
        let local_end = self.runtime.latest_presentation_end();
        let aperture = i64::from(self.sample_rate / crate::PERCEPTUAL_PRESENTATION_HZ);
        let armed = {
            let mut slot = match self.post_session.lock() {
                Ok(slot) => slot,
                Err(poisoned) => poisoned.into_inner(),
            };
            let Some(current) = slot.as_mut().filter(|current| {
                self.post_definition_is_current(current, session)
                    && current.state_epoch_samples.is_none()
                    && session.state_epoch_samples.is_none()
            }) else {
                return false;
            };
            if self.runtime.perceptual_rearm_pending() {
                return false; // A later tick must adjudicate the new witness before arming.
            }
            // A PRE that never answers must not leave "preparing" on screen for good. The
            // request keeps renewing, so an answer that comes later is still picked up.
            self.store_view(arming_status(current, now), None, None);
            let (Some(ready), Some(local_end)) = (ready, local_end) else {
                return true;
            };
            let Some(epoch) = common_future_epoch(local_end, ready.observed_end(), aperture) else {
                self.store_view(SpectrumViewStatus::Unavailable, None, None);
                return false;
            };
            if !self.runtime.set_perceptual_state_epoch(Some(epoch)) {
                self.store_view(SpectrumViewStatus::Unavailable, None, None);
                return false;
            }
            // No-op in production. The adversarial unit fixture pauses this transaction.
            after_epoch(epoch);
            current.state_epoch_samples = Some(epoch);
            current.perceptual_clock_wait = None;
            self.store_view(SpectrumViewStatus::WarmingUp, None, None);
            current.last_renewed = None;
            current.last_renewal_attempt = Some(now);
            current.started_at = Some(now);
            current.clone()
        };
        self.publish_post_request(&armed, post_instance_id, target)
    }

    fn post_session_is_current(&self, expected: &PostSession) -> bool {
        let slot = match self.post_session.lock() {
            Ok(slot) => slot,
            Err(poisoned) => poisoned.into_inner(),
        };
        slot.as_ref().is_some_and(|current| {
            self.post_definition_is_current(current, expected)
                && current.state_epoch_samples == expected.state_epoch_samples
        })
    }

    fn enable_current_post_runtime(&self, expected: &PostSession) -> Option<bool> {
        let mut slot = self.post_session.lock().unwrap_or_else(|e| e.into_inner());
        let current = slot.as_mut().filter(|current| {
            self.post_definition_is_current(current, expected)
                && current.state_epoch_samples == expected.state_epoch_samples
        })?;
        let enabled = self.set_active_runtime_enabled(expected.analysis_mode, true);
        if !enabled {
            current.last_renewed = None;
            current.last_renewal_attempt = None;
            self.store_view(SpectrumViewStatus::Unavailable, None, None);
        }
        Some(enabled)
    }

    fn rotate_perceptual_request(&self, expected: &PostSession) -> bool {
        let mut slot = match self.post_session.lock() {
            Ok(slot) => slot,
            Err(poisoned) => poisoned.into_inner(),
        };
        let Some(current) = slot.as_mut().filter(|current| {
            self.post_definition_is_current(current, expected)
                && current.state_epoch_samples == expected.state_epoch_samples
        }) else {
            return false;
        };
        if !self.runtime.set_perceptual_state_epoch(None) {
            return false;
        }
        self.reset_perceptual_request(current);
        true
    }

    fn reset_perceptual_request(&self, current: &mut PostSession) {
        let unarmed = current.state_epoch_samples.is_none();
        current.request_id = Uuid::new_v4();
        current.last_renewed = None;
        current.last_renewal_attempt = None;
        current.state_epoch_samples = None;
        current.started_at = None;
        // A fresh request may observe the same numerical endpoint after a rearm or seek.
        // Its first exact frame cannot inherit the previous request's presentation receipt.
        current.last_presented_at = None;
        current.last_presented_end_samples = None;
        current.spectrum_wrap = None;
        current.spectrum_first_lap = None;
        current.post_spectrum_receipt = None;
        // Rotating before PRE was ever matched does not restart the wait for an answer.
        let status = if unarmed {
            arming_status(current, self.clock_now())
        } else {
            current.perceptual_clock_wait = None;
            SpectrumViewStatus::WarmingUp
        };
        self.store_view(status, None, None);
    }

    fn retire_hidden_post_session(&self) {
        let retired = self
            .try_post_session()
            .and_then(|mut slot| (!self.post_visible()).then(|| slot.take()).flatten())
            .map(|session| (session.target, session.request_id));
        if let Some((target, request_id)) = retired {
            cleanup_owned_request(target.as_ref(), request_id);
        }
    }

    pub(super) fn with_visible_post_session<T>(
        &self,
        generation: u64,
        action: impl FnOnce(&mut Option<PostSession>) -> T,
    ) -> Option<T> {
        let mut slot = self.try_post_session()?;
        (self.visible_post_generation() == Some(generation)).then(|| action(&mut slot))
    }

    fn try_post_session(&self) -> Option<MutexGuard<'_, Option<PostSession>>> {
        match self.post_session.try_lock() {
            Ok(slot) => Some(slot),
            Err(TryLockError::WouldBlock) => None,
            Err(TryLockError::Poisoned(poisoned)) => {
                let mut slot = poisoned.into_inner();
                *slot = None;
                Some(slot)
            }
        }
    }
}
