//! Project scope projections over a fresh, invocation-local PRE inventory.
//! No lifetime cache, no claim, no selection mutation.
use super::*;
use crate::post_candidates::{enumerate_active_post_pair_candidates, PostCandidate};
use std::cell::OnceCell;

/// Explicit scope's expensive fallback is needed only for legacy/absent host evidence.
/// Reuse it within one observation, not across menus or the actual selection.
pub(crate) struct PairScopeEvidence<'a> {
    root: &'a Path,
    active_posts: OnceCell<Vec<PostCandidate>>,
}

impl<'a> PairScopeEvidence<'a> {
    pub(crate) fn new(root: &'a Path) -> Self {
        Self {
            root,
            active_posts: OnceCell::new(),
        }
    }

    pub(crate) fn with_active_posts(root: &'a Path, active: Vec<PostCandidate>) -> Self {
        Self {
            root,
            active_posts: OnceCell::from(active),
        }
    }

    pub(super) fn active_posts(&self) -> &[PostCandidate] {
        self.active_posts
            .get_or_init(|| enumerate_active_post_pair_candidates(self.root))
    }

    fn explicit_candidate_in_scope(
        &self,
        candidate: &PreCandidate,
        project: &str,
        daw: &str,
        host: u32,
    ) -> bool {
        if host != 0 && candidate.host_process_id == Some(host) {
            return true;
        }
        // Same predicate as explicit_candidate_is_in_post_scope's non-same-host branch:
        // only exact DAW-compatible candidates can use the guarded cross-shelf bridge.
        if candidate_matches_daw_session(candidate, daw)
            && host_process_is_compatible(candidate.host_process_id, host)
            && (candidate_belongs_to_project(candidate, project)
                || !self.active_posts().iter().any(|c| {
                    host != 0
                        && c.host_process_id == Some(host)
                        && c.project_uuid != project
                        && c.daw_session_id.as_deref() != Some(daw)
                }))
        {
            return true;
        }
        daw.is_empty()
            && candidate.daw_session_id.is_none()
            && candidate_belongs_to_project(candidate, project)
    }
}

pub(crate) fn live_pre_choices_from_inventory(
    kirin_root: &Path,
    inventory: &[PreCandidate],
    post_project_hash: &str,
    post_daw_session_id: &str,
) -> Vec<PreCandidate> {
    live_pre_choices_from_inventory_with_scope(
        &PairScopeEvidence::new(kirin_root),
        inventory,
        post_project_hash,
        post_daw_session_id,
    )
}

pub(crate) fn live_pre_choices_from_inventory_with_scope(
    scope: &PairScopeEvidence<'_>,
    inventory: &[PreCandidate],
    post_project_hash: &str,
    post_daw_session_id: &str,
) -> Vec<PreCandidate> {
    let host_process_id = crate::post_candidates::current_host_process_id();
    inventory
        .iter()
        .filter(|candidate| {
            scope.explicit_candidate_in_scope(
                candidate,
                post_project_hash,
                post_daw_session_id,
                host_process_id,
            )
        })
        .cloned()
        .collect()
}

#[cfg(test)]
pub(crate) fn select_live_pre_pair_choice_from_inventory(
    kirin_root: &Path,
    inventory: &[PreCandidate],
    instance_id: &str,
    post_project_hash: &str,
    post_daw_session_id: &str,
) -> Option<(SelectedPre, String)> {
    select_live_pre_pair_choice_from_inventory_with_scope(
        &PairScopeEvidence::new(kirin_root),
        inventory,
        instance_id,
        post_project_hash,
        post_daw_session_id,
    )
}

pub(super) fn select_live_pre_pair_choice_from_inventory_with_scope(
    scope: &PairScopeEvidence<'_>,
    inventory: &[PreCandidate],
    instance_id: &str,
    post_project_hash: &str,
    post_daw_session_id: &str,
) -> Option<(SelectedPre, String)> {
    let host_process_id = crate::post_candidates::current_host_process_id();
    let candidate = inventory.iter().find(|candidate| {
        candidate.instance_id == instance_id
            && scope.explicit_candidate_in_scope(
                candidate,
                post_project_hash,
                post_daw_session_id,
                host_process_id,
            )
    })?;
    let project_dir = candidate_project_dir(candidate)?;
    Some((
        SelectedPre {
            instance_id: candidate.instance_id.clone(),
            pre_json: candidate.path.clone(),
            project_dir,
            daw_session_id: candidate.daw_session_id.clone(),
            host_process_id: candidate.host_process_id,
        },
        candidate.name.clone().unwrap_or_default(),
    ))
}

/// Use the already enumerated exact identities for claim display. Name-only legacy
/// claims keep the existing strict fresh/unique Arm resolver and never guess from a
/// live (possibly stale or bypassed) list. A missing exact ID never falls back to a name.
#[cfg(test)]
pub(crate) fn resolve_published_pair_claim_for_arm_from_inventory(
    kirin_root: &Path,
    inventory: &[PreCandidate],
    pair_pre_name: Option<&str>,
    paired_pre_instance_id: Option<&str>,
    post_project_hash: &str,
    post_daw_session_id: &str,
) -> Option<SelectedPre> {
    resolve_published_pair_claim_for_arm_from_inventory_with_scope(
        &PairScopeEvidence::new(kirin_root),
        inventory,
        pair_pre_name,
        paired_pre_instance_id,
        post_project_hash,
        post_daw_session_id,
    )
}

#[cfg(test)]
pub(crate) fn resolve_published_pair_claim_for_arm_from_inventory_with_scope(
    scope: &PairScopeEvidence<'_>,
    inventory: &[PreCandidate],
    pair_pre_name: Option<&str>,
    paired_pre_instance_id: Option<&str>,
    post_project_hash: &str,
    post_daw_session_id: &str,
) -> Option<SelectedPre> {
    if let Some(instance_id) = paired_pre_instance_id.filter(|id| !id.is_empty()) {
        return select_live_pre_pair_choice_from_inventory_with_scope(
            scope,
            inventory,
            instance_id,
            post_project_hash,
            post_daw_session_id,
        )
        .map(|(selected, _)| selected);
    }
    resolve_published_pair_claim_for_arm(
        scope.root,
        pair_pre_name,
        None,
        post_project_hash,
        post_daw_session_id,
    )
}

#[cfg(test)]
#[path = "inventory_tests.rs"]
mod tests;
