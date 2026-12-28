//! Scope projection from a single live inventory; never reserves or selects a pair.
use super::*;

fn daw_session_matches(candidate: &PostCandidate, daw_session_id: &str) -> bool {
    !daw_session_id.is_empty()
        && candidate
            .daw_session_id
            .as_deref()
            .is_some_and(|candidate_daw| candidate_daw == daw_session_id)
}

pub fn current_host_process_id() -> u32 {
    std::process::id()
}

pub fn broadcast_scope_ids_match(
    local_daw_session_id: &str,
    local_host_process_id: u32,
    remote_daw_session_id: &str,
    remote_host_process_id: u32,
) -> bool {
    if !local_daw_session_id.is_empty() && !remote_daw_session_id.is_empty() {
        return local_daw_session_id == remote_daw_session_id;
    }
    if !local_daw_session_id.is_empty() || !remote_daw_session_id.is_empty() {
        return false;
    }

    local_host_process_id != 0
        && remote_host_process_id != 0
        && local_host_process_id == remote_host_process_id
}

fn host_process_matches(candidate: &PostCandidate, host_process_id: u32) -> bool {
    host_process_id != 0 && candidate.host_process_id == Some(host_process_id)
}

fn broadcast_scope_matches(
    candidate: &PostCandidate,
    daw_session_id: &str,
    host_process_id: u32,
) -> bool {
    if daw_session_matches(candidate, daw_session_id) {
        return true;
    }

    let candidate_has_daw = candidate
        .daw_session_id
        .as_deref()
        .is_some_and(|daw| !daw.is_empty());
    if !daw_session_id.is_empty() || candidate_has_daw {
        return false;
    }

    host_process_matches(candidate, host_process_id)
}

/// Active POST candidates in the same DAW session, spanning AU/VST3 project UUID shelves.
///
/// Missing `daw_session_id` is not treated as a DAW-session match. Callers that need tolerance for
/// hosts that restore instance-scoped DAW IDs should use the broadcast-scope helper, which keeps a
/// same-host single POST shelf together and fails closed when another shelf makes the host
/// ambiguous.
pub fn enumerate_active_post_pair_candidates_for_daw_session(
    kirin_root: &Path,
    daw_session_id: &str,
) -> Vec<PostCandidate> {
    enumerate_active_post_pair_candidates(kirin_root)
        .into_iter()
        .filter(|c| daw_session_matches(c, daw_session_id))
        .collect()
}

/// Active POST candidates in the same broadcast scope.
///
/// `daw_session_id` is preferred when the host gives a coherent document identity. Some DAW/plugin
/// wrapper combinations restore this value per instance instead. In that shape, all POSTs from the
/// currently visible document still share one POST project shelf, so same-host candidates from a
/// single POST shelf are kept together. If the same host exposes multiple POST shelves, fallback
/// closes and only exact DAW-session matches are returned.
pub fn enumerate_active_post_pair_candidates_for_broadcast_scope(
    kirin_root: &Path,
    daw_session_id: &str,
    host_process_id: u32,
) -> Vec<PostCandidate> {
    broadcast_scope_from_candidates(
        &enumerate_active_post_pair_candidates(kirin_root),
        daw_session_id,
        host_process_id,
    )
}

/// Live POST pair claims in the same DAW/broadcast scope.
///
/// This is deliberately independent of signal bypass. A bypassed POST cannot measure, but its
/// explicit PRE ownership and PAIR indicator must not silently move to another POST.
pub fn enumerate_live_post_pair_candidates_for_broadcast_scope(
    kirin_root: &Path,
    daw_session_id: &str,
    host_process_id: u32,
) -> Vec<PostCandidate> {
    broadcast_scope_from_candidates(
        &enumerate_live_post_pair_candidates(kirin_root),
        daw_session_id,
        host_process_id,
    )
}

/// Filter one already-read complete inventory. The caller still owns freshness/budget checks.
/// Re-reading the directory for each scope costs a second full scan and may mix snapshots.
pub(crate) fn broadcast_scope_from_candidates(
    candidates: &[PostCandidate],
    daw_session_id: &str,
    host_process_id: u32,
) -> Vec<PostCandidate> {
    if !daw_session_id.is_empty() {
        let same_host = same_host_single_project_candidates(candidates, host_process_id);
        if !same_host.is_empty() {
            return same_host;
        }
    }
    candidates
        .iter()
        .filter(|candidate| broadcast_scope_matches(candidate, daw_session_id, host_process_id))
        .cloned()
        .collect()
}

fn same_host_single_project_candidates(
    candidates: &[PostCandidate],
    host_process_id: u32,
) -> Vec<PostCandidate> {
    if host_process_id == 0 {
        return Vec::new();
    }
    let same_host: Vec<PostCandidate> = candidates
        .iter()
        .filter(|c| c.host_process_id == Some(host_process_id))
        .cloned()
        .collect();
    let projects = same_host
        .iter()
        .map(|c| c.project_uuid.as_str())
        .collect::<BTreeSet<_>>();
    if projects.len() == 1 {
        same_host
    } else {
        Vec::new()
    }
}

#[cfg(test)]
#[path = "post_candidate_scope_tests.rs"]
mod tests;
