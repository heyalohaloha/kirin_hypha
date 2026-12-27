//! Bounded All Stop reception for the POST IO coordinator.

use std::path::Path;
use std::sync::{Arc, RwLock};

use crate::all_stop_signal::{self, ALL_STOP_BROADCAST_STALE_SECS};
use crate::broadcast_edge::BroadcastEdgeMemory;
use crate::record::RecordStateMachine;

use super::TriggerStopResolutionFn;

#[allow(clippy::too_many_arguments)]
pub(super) fn poll_post_broadcasts(
    base_dir: &Path,
    project_hash: &str,
    instance_id: &str,
    daw_session_id: &Arc<RwLock<String>>,
    record_sm: &RecordStateMachine,
    processed_stop: &mut BroadcastEdgeMemory,
    trigger_stop_resolution: &TriggerStopResolutionFn,
) {
    let now_chrono = chrono::Utc::now();
    let daw_session_id_snapshot = super::identity::read_daw_session_id_arc(daw_session_id);
    let host_process_id_snapshot = crate::current_host_process_id();
    let stop_broadcasts = all_stop_signal::read_current_stop_broadcast(base_dir, project_hash);
    for (originator_iid, broadcast) in stop_broadcasts.into_iter().take(1) {
        let stop_key = if broadcast.has_generation() {
            broadcast.capture_generation_id.clone()
        } else {
            format!("legacy:{}", broadcast.started_at)
        };
        if !super::identity::broadcast_scope_or_same_project_host_matches(
            &daw_session_id_snapshot,
            host_process_id_snapshot,
            &broadcast.daw_session_id,
            broadcast.host_process_id,
        ) {
            continue;
        }
        if broadcast.has_generation()
            && !super::policy::generation_stop_authorizes_post(
                base_dir,
                project_hash,
                instance_id,
                &broadcast,
            )
        {
            continue;
        }
        if !broadcast.has_generation()
            && all_stop_signal::is_stop_broadcast_stale(
                &broadcast,
                now_chrono,
                ALL_STOP_BROADCAST_STALE_SECS,
            )
        {
            processed_stop.remember(&originator_iid, &stop_key);
            log::debug!(
                "[all_stop] stale broadcast cached without fire: originator={}",
                originator_iid
            );
            continue;
        }
        if originator_iid == instance_id {
            continue;
        }
        if processed_stop.contains(&originator_iid, &stop_key) {
            continue;
        }
        processed_stop.remember(&originator_iid, &stop_key);
        let scan_dir = all_stop_signal::stop_signals_dir(base_dir, project_hash);
        log::info!(
            "[all_stop] new broadcast detected: originator={} started_at={} scan_dir={}",
            originator_iid,
            broadcast.started_at,
            scan_dir.display()
        );
        // A Stop for a generation aborted before its commit ends an aborted Record: when this POST
        // still records that generation's session, its display closes without a short result, as
        // on the ACK path (INV-A4).
        let aborted =
            aborted_member_generation(base_dir, project_hash, instance_id, record_sm, &broadcast);
        trigger_stop_resolution(&originator_iid, &broadcast.started_at);
        if let Some(generation) = aborted {
            record_sm.abandon_record_display(generation);
        }
    }
}

/// The Record display generation this POST records for an aborted generation's Stop, if any.
fn aborted_member_generation(
    base_dir: &Path,
    project_hash: &str,
    instance_id: &str,
    record_sm: &RecordStateMachine,
    broadcast: &all_stop_signal::AllStopBroadcast,
) -> Option<u64> {
    if !broadcast.has_generation() || !record_sm.is_recording() {
        return None;
    }
    let aborted = matches!(
        crate::capture_generation_lifecycle::read_generation_terminal(
            base_dir,
            &broadcast.capture_generation_id,
            broadcast.generation_started_at_ms,
        ),
        Ok(Some(terminal))
            if terminal.terminal_reason
                == crate::capture_generation_lifecycle::GenerationTerminalReason::Aborted
    );
    let signal = crate::record_signal::read_signal(base_dir, project_hash, instance_id)?;
    (aborted
        && signal.capture_generation_id == broadcast.capture_generation_id
        && signal.generation_started_at_ms == broadcast.generation_started_at_ms
        && record_sm.record_session_id().as_deref() == Some(signal.session_id.as_str()))
    .then(|| record_sm.generation())
}
