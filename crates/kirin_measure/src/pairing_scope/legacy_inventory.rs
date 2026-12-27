//! Strict legacy name-only ownership resolution using the same role inventories.
use super::*;
use crate::post_candidates::PostCandidate;
use crate::pre_candidates::PrePairInventory;
use inventory::{select_live_pre_pair_choice_from_inventory_with_scope, PairScopeEvidence};

fn valid_named(pre: &PrePairInventory, name: &str) -> Vec<ScopedSelectedPre> {
    if name.is_empty() {
        return Vec::new();
    }
    pre.active
        .iter()
        .filter_map(|row| {
            let c = &row.candidate;
            if c.name.as_deref() != Some(name)
                || !row
                    .t
                    .as_deref()
                    .is_some_and(|t| t_age_within(t, crate::io_thread_post::NO_PRE_SECS))
            {
                return None;
            }
            Some(ScopedSelectedPre {
                selected: SelectedPre {
                    instance_id: c.instance_id.clone(),
                    pre_json: c.path.clone(),
                    project_dir: candidate_project_dir(c)?,
                    daw_session_id: c.daw_session_id.clone(),
                    host_process_id: c.host_process_id,
                },
                host_process_id: c.host_process_id,
                daw_session_id: c.daw_session_id.clone(),
            })
        })
        .collect()
}

fn scoped_dirs(pre: &PrePairInventory, post: &[PostCandidate], project: &str) -> Vec<PathBuf> {
    if project.is_empty() {
        return pre.fresh_projects.clone();
    }
    let names: HashSet<&str> = post
        .iter()
        .filter(|p| p.project_uuid == project)
        .filter_map(|p| p.pair_pre_name.as_deref())
        .filter(|name| !name.is_empty())
        .collect();
    if names.is_empty() {
        return pre.fresh_projects.clone();
    }
    let scored: Vec<_> = pre
        .fresh_projects
        .iter()
        .map(|dir| {
            let local: HashSet<&str> = pre
                .active
                .iter()
                .filter(|r| r.candidate.path.parent().and_then(Path::parent) == Some(dir.as_path()))
                .filter_map(|r| r.candidate.name.as_deref())
                .filter(|name| !name.is_empty())
                .collect();
            (dir, local.intersection(&names).count())
        })
        .collect();
    let best = scored.iter().map(|(_, n)| *n).max().unwrap_or(0);
    if best == 0 {
        Vec::new()
    } else {
        scored
            .into_iter()
            .filter(|(_, n)| *n == best)
            .map(|(p, _)| p.to_path_buf())
            .collect()
    }
}

fn exact_allowed(
    scope: &PairScopeEvidence<'_>,
    selected: &SelectedPre,
    project: &str,
    daw: &str,
    host: u32,
) -> bool {
    selected_matches_daw_session(selected, daw)
        && host_process_is_compatible(selected.host_process_id, host)
        && (selected_belongs_to_project(selected, project)
            || !scope.active_posts().iter().any(|p| {
                host != 0
                    && p.host_process_id == Some(host)
                    && p.project_uuid != project
                    && p.daw_session_id.as_deref() != Some(daw)
            }))
}

fn guarded(
    scope: &PairScopeEvidence<'_>,
    row: &ScopedSelectedPre,
    project: &str,
    daw: &str,
    host: u32,
) -> bool {
    if exact_allowed(scope, &row.selected, project, daw, host) {
        return false;
    }
    if host != 0
        && row.host_process_id == Some(host)
        && !scope
            .active_posts()
            .iter()
            .any(|p| p.host_process_id == Some(host) && p.project_uuid != project)
    {
        return false;
    }
    if !daw.is_empty() || row.daw_session_id.is_some() {
        return true;
    }
    !selected_belongs_to_project(&row.selected, project)
}

fn unique_unguarded(
    rows: Vec<ScopedSelectedPre>,
    scope: &PairScopeEvidence<'_>,
    project: &str,
    daw: &str,
    host: u32,
) -> Option<SelectedPre> {
    let row = select_unique_scoped_pre(rows)?;
    (!guarded(scope, &row, project, daw, host)).then_some(row.selected)
}

pub(super) fn legacy_claim_from_inventory(
    scope: &PairScopeEvidence<'_>,
    pre: &PrePairInventory,
    non_bypassed_post: &[PostCandidate],
    name: &str,
    project: &str,
    daw: &str,
) -> Option<SelectedPre> {
    let all = valid_named(pre, name);
    if all.is_empty() {
        return None;
    }
    let host = crate::post_candidates::current_host_process_id();
    let same_daw: Vec<_> = filter_by_daw_session(all.clone(), daw)
        .into_iter()
        .filter(|r| exact_allowed(scope, &r.selected, project, daw, host))
        .collect();
    if !same_daw.is_empty() {
        return select_unique_pre(same_daw);
    }
    if let Some(s) = unique_unguarded(all.clone(), scope, project, daw, host) {
        return Some(s);
    }
    let same_host = filter_by_host_process(all.clone(), host);
    if !same_host.is_empty() {
        if let Some(s) = unique_unguarded(same_host.clone(), scope, project, daw, host) {
            return Some(s);
        }
        let dirs = scoped_dirs(pre, non_bypassed_post, project);
        return unique_unguarded(
            same_host
                .into_iter()
                .filter(|r| dirs.contains(&r.selected.project_dir))
                .collect(),
            scope,
            project,
            daw,
            host,
        );
    }
    let dirs = scoped_dirs(pre, non_bypassed_post, project);
    unique_unguarded(
        all.into_iter()
            .filter(|r| dirs.contains(&r.selected.project_dir))
            .collect(),
        scope,
        project,
        daw,
        host,
    )
}

/// Exact claims remain authoritative; legacy names still require strict fresh and unique evidence.
pub(crate) fn resolve_owned_claim_from_pair_inventory(
    scope: &PairScopeEvidence<'_>,
    pre: &PrePairInventory,
    non_bypassed_post: &[PostCandidate],
    name: Option<&str>,
    exact: Option<&str>,
    project: &str,
    daw: &str,
) -> Option<SelectedPre> {
    if let Some(id) = exact.filter(|id| !id.is_empty()) {
        return select_live_pre_pair_choice_from_inventory_with_scope(
            scope, &pre.live, id, project, daw,
        )
        .map(|(selected, _)| selected);
    }
    legacy_claim_from_inventory(
        scope,
        pre,
        non_bypassed_post,
        name.filter(|n| !n.is_empty())?,
        project,
        daw,
    )
}
