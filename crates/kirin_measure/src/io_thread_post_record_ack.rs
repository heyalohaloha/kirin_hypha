//! POST Record acknowledgement and preset polling.

use super::format_pair_label;
use crate::plugin_data::Role as PluginDataRole;
use crate::record::RecordStateMachine;
use crate::record_signal::{self, SignalStatus};
#[cfg(feature = "test-support")]
use crate::record_writer::parse_iso8601_to_epoch_ms;
use crate::storage::StoragePaths;
use std::fs;
use std::path::Path;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
#[cfg(test)]
#[path = "io_thread_post_preparation_tests.rs"]
mod preparation_tests;

/// B-023 段階 4: record_signal の Acknowledged を検知して pair_label を更新。
///
/// `record_sm.is_recording()` でガードし、Stop 後の poll で削除前の Acknowledged
/// signal を読んで pair_label が復活する race を構造的に防ぐ。
/// 値変化時のみ書込（無音 idempotent / R-28 機能的沈黙）。
pub(super) fn poll_record_signal_ack(
    project_hash: &str,
    instance_id: &str,
    sample_rate: u32,
    record_sm: &Arc<RecordStateMachine>,
    pair_label: &Arc<Mutex<String>>,
    record_ingress: &crate::RecordIngress,
) {
    let base = match StoragePaths::default_platform() {
        Ok(paths) => paths.plugin_data_dir(),
        Err(_) => return,
    };
    poll_record_signal_ack_with_base(
        &base,
        project_hash,
        instance_id,
        sample_rate,
        record_sm,
        pair_label,
        record_ingress,
    );
}

pub(super) fn poll_record_signal_ack_with_base(
    base: &Path,
    project_hash: &str,
    instance_id: &str,
    _sample_rate: u32,
    record_sm: &Arc<RecordStateMachine>,
    pair_label: &Arc<Mutex<String>>,
    record_ingress: &crate::RecordIngress,
) {
    let Some(signal) =
        crate::all_stop_signal::poll_gate::read_signal(base, project_hash, instance_id)
    else {
        return;
    };
    if exit_if_generation_aborted(base, instance_id, record_sm, &signal, record_ingress) {
        return;
    }
    if signal.status != SignalStatus::Acknowledged {
        return;
    }
    if signal.expected_wav.is_some()
        && !signal
            .expected_wav
            .as_ref()
            .is_some_and(crate::record_expected::ExpectedWavMetadata::is_usable)
    {
        log::warn!(
            "[IOThread POST] ACK has invalid expected WAV metadata; Record may publish with \
             degraded integrity \
             (post_iid={})",
            instance_id
        );
    }
    if !record_sm.is_recording() {
        #[cfg(not(feature = "test-support"))]
        return;
        #[cfg(feature = "test-support")]
        {
            if !crate::capture_generation::record_fixture::admits(&signal) {
                return;
            }
            let sample_rate = _sample_rate;
            // A durable ACK is historical state, not permission to start a producer after an IO/DAW
            // restart. Only the exact live preparation lease may re-arm this POST. Once a generation
            // is committed, `preparing.json` is retired and an already-running writer continues from
            // memory; a fresh state machine must remain in Watch.
            if !post_ack_generation_is_authorized(base, project_hash, instance_id, &signal) {
                return;
            }
            let Some(started_at_ms) = parse_iso8601_to_epoch_ms(&signal.started_at) else {
                log::warn!(
                "[IOThread POST] ACK ignored: started_at invalid (post_iid={}, started_at={:?})",
                instance_id,
                signal.started_at
            );
                return;
            };
            let now_ms = crate::record_writer::now_epoch_ms();
            if now_ms < started_at_ms {
                return;
            }
            if crate::record_writer::record_session_closed_for_role_instance(
                base,
                project_hash,
                instance_id,
                PluginDataRole::Post,
                &signal.session_id,
            ) {
                log::warn!(
                    "[IOThread POST] ACK ignored: session already closed on disk \
                 (session={}, post_iid={})",
                    signal.session_id,
                    instance_id
                );
                return;
            }
            if crate::record_writer_claim::writer_claim_active(
                base,
                project_hash,
                &signal.session_id,
                PluginDataRole::Post,
                instance_id,
            )
            .unwrap_or(false)
            {
                log::warn!(
                    "[IOThread POST] ACK ignored: writer already active \
                 (session={}, post_iid={})",
                    signal.session_id,
                    instance_id
                );
                return;
            }
            // Prepare the reusable in-memory lane before claiming this session on disk. A second Record
            // may arrive while the prior Record consumer is completing its drain; that transient must
            // remain retryable and must not strand a durable entry claim.
            let next_generation = record_sm.generation().saturating_add(1);
            if !record_ingress.prepare_for_generation(next_generation) {
                log::warn!(
                    "[IOThread POST] ACK ignored: Record ingest lane is not drained/prepared \
                 (generation={}, session={}, post_iid={})",
                    next_generation,
                    signal.session_id,
                    instance_id
                );
                return;
            }
            match crate::record_entry_lock::claim_record_entry(
                base,
                project_hash,
                &signal.session_id,
                PluginDataRole::Post,
                instance_id,
            ) {
                Ok(owner) => {
                    record_sm.remember_io_entry_owner(&signal.session_id, next_generation, owner);
                }
                Err(crate::record_entry_lock::RecordEntryLockError::AlreadyActive { .. }) => {
                    log::warn!(
                        "[IOThread POST] ACK ignored: record entry already owned \
                     (session={}, post_iid={})",
                        signal.session_id,
                        instance_id
                    );
                    return;
                }
                Err(e) => {
                    log::warn!(
                        "[IOThread POST] ACK ignored: record entry claim failed \
                     (session={}, post_iid={}): {}",
                        signal.session_id,
                        instance_id,
                        e
                    );
                    return;
                }
            }
            match record_sm.try_enter_record_started_at_clock_window_transaction(
                crate::License::Os,
                started_at_ms,
                signal.started_at_position_samples,
                signal.expected_end_position_samples_for_sample_rate(sample_rate),
                signal.session_id.clone(),
            ) {
                Ok(()) => {
                    log::info!(
                    "[IOThread POST] ACK received; POST entered Record (session={}, post_iid={})",
                    signal.session_id,
                    instance_id
                );
                    // The abort may have landed between the authorization above and this entry.
                    if exit_if_generation_aborted(
                        base,
                        instance_id,
                        record_sm,
                        &signal,
                        record_ingress,
                    ) {
                        return;
                    }
                }
                Err(crate::record::TransitionError::AlreadyRecording) => {
                    if crate::cleanup::retire_failed_record_entry(
                        record_sm,
                        record_ingress,
                        next_generation,
                    ) {
                        return;
                    }
                }
                Err(e) => {
                    crate::cleanup::retire_failed_record_entry(
                        record_sm,
                        record_ingress,
                        next_generation,
                    );
                    log::warn!("[IOThread POST] ACK Record enter rejected: {:?}", e);
                    return;
                }
            }
        }
    }
    // A prior ACK must not relabel a newer Record, including while its producer is draining.
    if !record_sm.is_recording()
        || record_sm.record_session_id().as_deref() != Some(signal.session_id.as_str())
    {
        return;
    }
    publish_post_preparation(base, project_hash, instance_id, record_sm, &signal);
    let new_label = format_pair_label(&signal.paired_pre_name, &signal.target_pre_instance_id);
    if let Ok(mut g) = pair_label.lock() {
        if *g != new_label {
            log::info!(
                "[IOThread POST] pair_label updated: {} (paired_pre_name={:?})",
                new_label,
                signal.paired_pre_name
            );
            *g = new_label;
        }
    }
}

fn publish_post_preparation(
    base: &Path,
    project: &str,
    instance: &str,
    sm: &RecordStateMachine,
    signal: &record_signal::RecordSignal,
) {
    let generation = sm.generation();
    if sm.is_recording() && sm.record_session_id().as_deref() == Some(signal.session_id.as_str()) {
        if let Some(owner) = sm.io_entry_owner(&signal.session_id, generation) {
            if let Err(error) = crate::record_entry_lock::publish_measure_preparation(
                base,
                project,
                PluginDataRole::Post,
                instance,
                signal,
                generation,
                sm.measure_preparation_samples(generation),
                &owner,
            ) {
                log::warn!("POST preparation progress could not be published: {error}");
            }
        }
    }
}

/// A Record whose producers missed the readiness deadline is aborted before it is committed. The
/// abort releases this POST's signal before writing its stop broadcast, and an originator ignores
/// its own broadcast, so a POST that entered Record from the ACK it read just before the abort
/// would keep recording alone. Return it to Watch, keeping the pair, from that same signal.
fn exit_if_generation_aborted(
    base: &Path,
    instance_id: &str,
    record_sm: &RecordStateMachine,
    signal: &record_signal::RecordSignal,
    record_ingress: &crate::RecordIngress,
) -> bool {
    if !record_sm.is_recording()
        || signal.capture_generation_id.trim().is_empty()
        || record_sm.record_session_id().as_deref() != Some(signal.session_id.as_str())
    {
        return false;
    }
    let aborted = matches!(
        crate::capture_generation_lifecycle::read_generation_terminal(
            base,
            &signal.capture_generation_id,
            signal.generation_started_at_ms,
        ),
        Ok(Some(terminal))
            if terminal.terminal_reason
                == crate::capture_generation_lifecycle::GenerationTerminalReason::Aborted
    );
    if aborted {
        log::warn!(
            "[IOThread POST] Record aborted before commit; POST returns to Watch \
             (session={}, post_iid={})",
            signal.session_id,
            instance_id
        );
        let generation = record_sm.generation();
        crate::cleanup::exit_record_releasing_unattached_lane(record_sm, record_ingress);
        // An aborted Record shows no short result; the late drain cannot finalize one.
        record_sm.abandon_record_display(generation);
    }
    aborted
}

#[cfg(any(test, feature = "test-support"))]
pub(super) fn post_ack_generation_is_authorized(
    base: &Path,
    project_hash: &str,
    post_instance_id: &str,
    signal: &record_signal::RecordSignal,
) -> bool {
    // Legacy signals retain their old compatibility path, but every signal emitted by the
    // current producer carries an immutable generation and is governed by the strict lease.
    if signal.capture_generation_id.trim().is_empty() {
        return true;
    }
    let Ok(Some(generation)) = crate::capture_generation::read_producer_authorized_generation(
        base,
        project_hash,
        &signal.capture_generation_id,
        signal.generation_started_at_ms,
    ) else {
        return false;
    };
    // The immutable roster was assembled only after operation-group resolution and is already
    // bound to one live host process plus exact project/POST/session/PRE identities below. Some
    // hosts assign distinct non-empty DAW ids to AU and VST3 instances in the same document; a
    // second DAW-id equality check here would acknowledge the PRE but strand the corresponding
    // POST forever. No scope is widened: a signal absent from the exact roster still fails.
    if generation.host_process_id != crate::current_host_process_id() {
        return false;
    }
    generation
        .member(project_hash, post_instance_id)
        .is_some_and(|member| {
            member.record_session_id == signal.session_id
                && member.pre_instance_id == signal.target_pre_instance_id
        })
}

// ── preset/ poller ──────────────────────────────────────────────────────────

pub(super) fn current_preset_exists(preset_dir: &Path) -> bool {
    fs::metadata(preset_dir.join("current.json"))
        .map(|metadata| metadata.is_file())
        .unwrap_or(false)
}

pub(super) fn poll_preset_availability(
    project_hash: &str,
    preset_available: &Arc<AtomicBool>,
    last_seen: &mut Option<bool>,
) {
    let preset_dir = match StoragePaths::default_platform() {
        // B-128 (G-115-370): within-base wall（preset availability read。preset_dir 同等の inline 構築）。
        Ok(paths) => paths
            .plugin_data_dir()
            .join(&*crate::path_identity::guard_path_component(
                project_hash,
                "io_thread_post.poll_preset.project_hash",
            ))
            .join(crate::preset::PRESET_SUBDIR),
        Err(_) => {
            if *last_seen != Some(false) {
                log::info!("[preset] unavailable");
                *last_seen = Some(false);
            }
            preset_available.store(false, Ordering::Relaxed);
            return;
        }
    };
    let available = current_preset_exists(&preset_dir);
    preset_available.store(available, Ordering::Relaxed);

    if *last_seen != Some(available) {
        if available {
            log::info!("[preset] available");
        } else {
            log::info!("[preset] unavailable");
        }
        *last_seen = Some(available);
    }
}
