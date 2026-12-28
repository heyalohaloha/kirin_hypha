//! Exact instance plus project identity. No fallback to a name or read order.
use super::*;

fn unique<T>(xs: impl Iterator<Item = T>) -> Option<T> {
    let mut xs = xs;
    let first = xs.next()?;
    xs.next().is_none().then_some(first)
}
/// Resolve an instance-only request. Prefer a unique exact project, then
/// a unique exact DAW session; if neither resolves an ambiguity, wait.
pub fn select_live_pre_pair_choice_by_instance_for_post_project_in_session(
    kirin_root: &Path,
    instance_id: &str,
    post_project_hash: &str,
    post_daw_session_id: &str,
) -> Option<(SelectedPre, String)> {
    resolve_exact_live_pre_pair_choice(
        kirin_root,
        instance_id,
        post_project_hash,
        post_daw_session_id,
    )
    .ok()
    .flatten()
}

/// Ambiguity is distinct from absence: callers can preserve the existing pair and explain it.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct DuplicatePreIdentity;

pub fn resolve_exact_live_pre_pair_choice(
    kirin_root: &Path,
    instance_id: &str,
    post_project_hash: &str,
    post_daw_session_id: &str,
) -> Result<Option<(SelectedPre, String)>, DuplicatePreIdentity> {
    let options = enumerate_live_pre_pair_choices_for_post_project_in_session(
        kirin_root,
        post_project_hash,
        post_daw_session_id,
    )
    .into_iter()
    .filter(|c| c.instance_id == instance_id)
    .collect::<Vec<_>>();
    let candidate = if options.is_empty() {
        return Ok(None);
    } else if options.len() == 1 {
        &options[0]
    } else {
        unique(
            options
                .iter()
                .filter(|c| candidate_belongs_to_project(c, post_project_hash)),
        )
        .or_else(|| {
            unique(
                options
                    .iter()
                    .filter(|c| candidate_matches_daw_session(c, post_daw_session_id)),
            )
        })
        .ok_or(DuplicatePreIdentity)?
    };
    let Some(project_dir) = candidate_project_dir(candidate) else {
        return Ok(None);
    };
    let name = candidate.name.clone().unwrap_or_default();
    Ok(Some((
        SelectedPre {
            instance_id: candidate.instance_id.clone(),
            pre_json: candidate.path.clone(),
            project_dir,
            daw_session_id: candidate.daw_session_id.clone(),
            host_process_id: candidate.host_process_id,
        },
        name,
    )))
}
