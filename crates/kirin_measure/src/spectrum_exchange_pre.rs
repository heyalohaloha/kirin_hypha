//! PRE exchange tick with every filesystem operation outside the session lock.

use std::sync::{MutexGuard, TryLockError};

use super::*;
use crate::spectrum_runtime::SpectrumHistoryRead;
#[path = "spectrum_exchange_pre_clock.rs"]
mod clock_publication;
#[path = "spectrum_exchange_pre_perceptual.rs"]
mod perceptual_transaction;

impl SpectrumCoordinator {
    /// PRE IO-thread tick. An active exact request may be called at the 30 Hz Analysis cadence.
    pub(crate) fn pre_tick(&self, pre_instance_id: &str, instance_dir: &Path) -> bool {
        self.pre_tick_observed(pre_instance_id, instance_dir, || {})
    }

    fn pre_tick_observed(
        &self,
        pre_instance_id: &str,
        instance_dir: &Path,
        after_read: impl FnOnce(),
    ) -> bool {
        let Some(read_revision) = self.next_pre_read_revision() else {
            return false;
        };
        let request = validated_request(
            instance_dir,
            pre_instance_id,
            self.sample_rate,
            self.clock_unix_ms(),
        );
        after_read();
        let Some(ValidatedRequest {
            request_id,
            analysis_mode,
            channel_mode,
            spectrum_scope,
            state_epoch_samples: requested_epoch,
            attack_band,
        }) = request
        else {
            self.retire_pre_session(read_revision);
            return false;
        };
        if !self.prepare_pre_session(
            read_revision,
            request_id,
            instance_dir,
            analysis_mode,
            channel_mode,
            spectrum_scope,
            attack_band,
        ) {
            return false;
        }
        if analysis_mode == AnalysisViewMode::Perceptual {
            if let Some(active) = self.service_perceptual_handshake(
                request_id,
                pre_instance_id,
                instance_dir,
                requested_epoch,
            ) {
                return active;
            }
        }
        self.publish_pre_snapshot(request_id, pre_instance_id, analysis_mode, instance_dir)
    }

    fn next_pre_read_revision(&self) -> Option<u64> {
        let mut revision = self.pre_request_read_revision.load(Ordering::Acquire);
        loop {
            let next = revision.checked_add(1)?;
            match self.pre_request_read_revision.compare_exchange_weak(
                revision,
                next,
                Ordering::AcqRel,
                Ordering::Acquire,
            ) {
                Ok(_) => return Some(next),
                Err(current) => revision = current,
            }
        }
    }

    #[allow(clippy::too_many_arguments)]
    fn prepare_pre_session(
        &self,
        read_revision: u64,
        request_id: Uuid,
        instance_dir: &Path,
        analysis_mode: AnalysisViewMode,
        channel_mode: SpectrumChannelMode,
        spectrum_scope: SpectrumScope,
        attack_band: Option<AttackBand>,
    ) -> bool {
        let mut slot = match self.try_pre_session() {
            Some(slot) => slot,
            None => return false,
        };
        if self.pre_request_read_revision.load(Ordering::Acquire) != read_revision {
            return false;
        }
        // The descriptor's mode and epoch owner cannot change separately from its session.
        if !self.runtime.set_analysis_mode(analysis_mode)
            || !self.runtime.set_channel_mode(channel_mode)
            || !self.runtime.set_spectrum_scope(spectrum_scope)
        {
            if !slot.as_ref().is_some_and(|current| current.awaiting_rearm) {
                let _ = slot.take();
            }
            self.disable_analysis_runtimes();
            return false;
        }
        if let Some(runtime) = self.attack_runtime.as_ref() {
            runtime.set_band(attack_band);
        }
        if slot.as_ref().map(|state| state.request_id) != Some(request_id) {
            self.restart_session_runtimes(analysis_mode);
            if !self.set_active_runtime_enabled(analysis_mode, true) {
                if !slot.as_ref().is_some_and(|current| current.awaiting_rearm) {
                    *slot = None;
                }
                return false;
            }
            *slot = Some(PreSession {
                request_id,
                last_written_end: None,
                last_write_attempt_end: None,
                last_write_attempt_at: None,
                last_ready_written_at: None,
                instance_dir: instance_dir.to_path_buf(),
                state_epoch_samples: None,
                awaiting_rearm: false,
            });
        }
        // An expired request may leave its rearm tombstone while the runtime is disabled.
        self.set_active_runtime_enabled(analysis_mode, true)
    }

    fn publish_pre_ready(
        &self,
        request_id: Uuid,
        pre_instance_id: &str,
        instance_dir: &Path,
        observed_end: i64,
        rearm_required: bool,
        publish: bool,
    ) -> bool {
        if !publish {
            return true;
        }
        let issued_at_unix_ms = self.clock_unix_ms();
        let ready = AnalysisReady::new(
            request_id,
            pre_instance_id,
            self.sample_rate,
            observed_end,
            rearm_required,
            issued_at_unix_ms.saturating_add(REQUEST_LEASE_MS),
        );
        if write_ready(instance_dir, &ready).is_err() {
            return false;
        }
        if self.clock_unix_ms() > issued_at_unix_ms.saturating_add(REQUEST_LEASE_MS) {
            return false;
        }
        if self.pre_session_is_current(request_id, None)
            && self.pre_request_is_live(instance_dir, pre_instance_id, request_id)
        {
            self.exchange_worker.record_published_update();
            true
        } else {
            false
        }
    }

    fn publish_pre_snapshot(
        &self,
        request_id: Uuid,
        pre_instance_id: &str,
        analysis_mode: AnalysisViewMode,
        instance_dir: &Path,
    ) -> bool {
        // One PRE filesystem publisher per coordinator, never the session lock.
        // An older lap must not retire bytes a concurrent tick just published
        // under the same request ID. Competing ticks do not wait for IO.
        let mut spectrum_io = if analysis_mode == AnalysisViewMode::Spectrum {
            let Ok(guard) = self.pre_spectrum_publication.try_lock() else {
                return true;
            };
            Some(guard)
        } else {
            None
        };
        let clock = self.runtime.analysis_clock_token();
        let mut completed = None;
        let spectrum_current =
            |completed: Option<(SpectrumLapOrigin, u64, bool, Option<Instant>)>| {
                let Some((lap, origin_epoch, full, written_at)) = completed else {
                    return false;
                };
                let live_lap = self.runtime.spectrum_transport_lap();
                self.runtime.spectrum_clock_is_current(clock.0)
                    && self.runtime.analysis_clock_token() == clock
                    && (live_lap == lap.lap
                        || (full
                            && lap.lap.checked_add(1) == Some(live_lap)
                            && written_at.is_some_and(|at| {
                                self.clock_now().saturating_duration_since(at) < PRESENTATION_HOLD
                            })))
                    && self.runtime.lap_origin_epoch_is_current(origin_epoch)
            };
        let (newest_end, bytes, expected_epoch) = match analysis_mode {
            AnalysisViewMode::Spectrum => {
                if self.runtime.spectrum_clock_kind().is_none() {
                    return self.remove_local_spectrum_publication(request_id, instance_dir);
                }
                let (history, clock_kind, written_at) = match self
                    .runtime
                    .read_history_for_exchange()
                {
                    SpectrumHistoryRead::Ready {
                        history,
                        clock: Some(clock),
                        written_at,
                        ..
                    } => (history, clock, written_at),
                    SpectrumHistoryRead::Busy(_) => return true,
                    _ => return self.remove_local_spectrum_publication(request_id, instance_dir),
                };
                completed = history
                    .lap_origin()
                    .zip(history.local_origin_epoch())
                    .zip(history.newest())
                    .map(|((lap, origin_epoch), frame)| {
                        (
                            lap,
                            origin_epoch,
                            frame.scope == crate::spectrum::SpectrumScope::Full,
                            written_at,
                        )
                    });
                if !spectrum_current(completed) {
                    return self.remove_local_spectrum_publication(request_id, instance_dir);
                }
                (
                    history.newest().map(|frame| frame.presentation_end_samples),
                    encode_snapshot(request_id, clock_kind, &history),
                    None,
                )
            }
            AnalysisViewMode::Perceptual => {
                let Some((history, clock_kind)) = self.runtime.try_perceptual_history_with_clock()
                else {
                    return true;
                };
                (
                    history.newest().map(|frame| frame.presentation_end_samples),
                    encode_perceptual_snapshot_with_clock(request_id, &history, clock_kind),
                    self.runtime.perceptual_state_epoch(),
                )
            }
            AnalysisViewMode::Attack => {
                let Some(history) = self
                    .attack_runtime
                    .as_ref()
                    .and_then(|runtime| runtime.try_history())
                else {
                    return true;
                };
                let observations = match self
                    .attack_runtime
                    .as_ref()
                    .map(|runtime| runtime.try_observation_snapshot_result())
                {
                    Some(Ok(observations)) => observations,
                    Some(Err(
                        crate::attack_runtime::snapshot::AttackObservationReadError::Busy,
                    )) => {
                        return true;
                    }
                    _ => {
                        return self
                            .remove_unavailable_attack_publication(request_id, instance_dir);
                    }
                };
                let revision = history.waveform().next_back().map(|_| {
                    let mut hash = sha2::Sha256::new();
                    use sha2::Digest;
                    hash.update(history.revision().to_le_bytes());
                    hash.update(observations.revision.to_le_bytes());
                    i64::from_le_bytes(hash.finalize()[..8].try_into().unwrap())
                });
                (
                    revision,
                    encode_attack_observation_snapshot(request_id, &history, &observations),
                    None,
                )
            }
            AnalysisViewMode::Absolute => return false,
        };
        let Some(newest_end) = newest_end else {
            return true;
        };
        let now = self.clock_now();
        let publish = {
            let mut slot = match self.try_pre_session() {
                Some(slot) => slot,
                None => return false,
            };
            let Some(current) = slot.as_mut().filter(|current| {
                current.request_id == request_id
                    && current.instance_dir == instance_dir
                    && current.state_epoch_samples == expected_epoch
            }) else {
                return false;
            };
            if let (Some(key), Some((lap, _, _, _))) = (spectrum_io.as_mut(), completed) {
                if key.replace((clock, lap)) != Some((clock, lap)) {
                    current.last_written_end = None;
                    current.last_write_attempt_end = None;
                    current.last_write_attempt_at = None;
                }
            }
            if current.last_written_end == Some(newest_end) {
                return true;
            }
            let retry_available = current.last_write_attempt_end != Some(newest_end)
                || current
                    .last_write_attempt_at
                    .is_none_or(|attempt| now.duration_since(attempt) >= REQUEST_RENEW_INTERVAL);
            if retry_available {
                current.last_write_attempt_end = Some(newest_end);
                current.last_write_attempt_at = Some(now);
            }
            retry_available
        };
        if !publish {
            return true;
        }
        if analysis_mode == AnalysisViewMode::Spectrum && !spectrum_current(completed) {
            return false;
        }
        let write_started = self.clock_now();
        let write_result = match analysis_mode {
            AnalysisViewMode::Spectrum => write_snapshot(instance_dir, &bytes),
            AnalysisViewMode::Perceptual => write_perceptual_snapshot(instance_dir, &bytes),
            AnalysisViewMode::Attack => write_attack_snapshot(instance_dir, &bytes),
            AnalysisViewMode::Absolute => return false,
        };
        if write_result.is_err() {
            let mut slot = match self.try_pre_session() {
                Some(slot) => slot,
                None => return false,
            };
            if let Some(current) = slot.as_mut().filter(|current| {
                current.request_id == request_id
                    && current.instance_dir == instance_dir
                    && current.state_epoch_samples == expected_epoch
                    && current.last_write_attempt_end == Some(newest_end)
            }) {
                current.last_write_attempt_end = None;
                current.last_write_attempt_at = None;
            }
            return false;
        }
        let request_is_live = self.clock_now().saturating_duration_since(write_started)
            <= PRESENTATION_HOLD
            && self.pre_request_is_live(instance_dir, pre_instance_id, request_id);
        if analysis_mode == AnalysisViewMode::Spectrum && !spectrum_current(completed) {
            // The completed IO wrote facts cloned under retired authority. Remove only this
            // request's result; returning to the same endpoint must perform a fresh write.
            self.remove_retired_spectrum_result(request_id, instance_dir);
            return false;
        }
        if !request_is_live {
            return false;
        }
        let mut slot = match self.try_pre_session() {
            Some(slot) => slot,
            None => return false,
        };
        let Some(current) = slot.as_mut().filter(|current| {
            current.request_id == request_id
                && current.instance_dir == instance_dir
                && current.state_epoch_samples == expected_epoch
        }) else {
            return false;
        };
        if analysis_mode == AnalysisViewMode::Spectrum && !spectrum_current(completed) {
            drop(slot);
            self.remove_retired_spectrum_result(request_id, instance_dir);
            return false;
        }
        current.last_written_end = Some(newest_end);
        self.exchange_worker.record_published_update();
        true
    }

    fn remove_unavailable_attack_publication(&self, request_id: Uuid, instance_dir: &Path) -> bool {
        {
            // Non-RT, bounded state-only critical section. Filesystem work follows guard release.
            let mut slot = match self.pre_session.lock() {
                Ok(slot) => slot,
                Err(poisoned) => poisoned.into_inner(),
            };
            let Some(current) = slot.as_mut().filter(|current| {
                current.request_id == request_id && current.instance_dir == instance_dir
            }) else {
                return false;
            };
            current.last_written_end = None;
            current.last_write_attempt_end = None;
            current.last_write_attempt_at = None;
        }
        // A newer/foreign request's publication is never owned by this invalidated session.
        if super::attack_codec::read_attack_snapshot_request_id(instance_dir) == Some(request_id)
            && read_attack_snapshot(instance_dir)
                .is_some_and(|snapshot| snapshot.request_id == request_id)
        {
            remove_attack_snapshot(instance_dir);
        }
        true
    }

    fn retire_pre_session(&self, read_revision: u64) {
        if let Some(mut slot) = self.try_pre_session() {
            if self.pre_request_read_revision.load(Ordering::Acquire) != read_revision {
                return;
            }
            let has_session = slot.is_some();
            if let Some(current) = slot.as_mut() {
                if self.runtime.analysis_mode() == AnalysisViewMode::Perceptual
                    && self.runtime.take_perceptual_rearm_required()
                {
                    current.awaiting_rearm = true;
                    current.state_epoch_samples = None;
                }
            }
            if let Some(current) = slot.as_mut().filter(|current| current.awaiting_rearm) {
                current.last_ready_written_at = None;
                Self::clear_pre_epoch_publication(current);
            } else {
                let _ = slot.take();
            }
            if has_session {
                self.disable_analysis_runtimes();
                if let Some(runtime) = self.attack_runtime.as_ref() {
                    runtime.set_band(None);
                }
                let _ = self.runtime.set_perceptual_state_epoch(None);
            }
        }
    }

    fn pre_session_is_current(&self, request_id: Uuid, epoch: Option<i64>) -> bool {
        let slot = match self.pre_session.lock() {
            Ok(slot) => slot,
            Err(poisoned) => poisoned.into_inner(),
        };
        slot.as_ref().is_some_and(|current| {
            current.request_id == request_id && current.state_epoch_samples == epoch
        })
    }

    fn pre_request_is_live(
        &self,
        instance_dir: &Path,
        pre_instance_id: &str,
        request_id: Uuid,
    ) -> bool {
        validated_request(
            instance_dir,
            pre_instance_id,
            self.sample_rate,
            self.clock_unix_ms(),
        )
        .is_some_and(|current| current.request_id == request_id)
    }

    fn try_pre_session(&self) -> Option<MutexGuard<'_, Option<PreSession>>> {
        match self.pre_session.try_lock() {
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

#[cfg(test)]
#[path = "spectrum_exchange_pre_tests.rs"]
mod tests;
