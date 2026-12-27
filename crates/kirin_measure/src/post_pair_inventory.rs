//! One POST shelf inventory with live and historical active projections.
use super::*;

#[derive(Default)]
pub(crate) struct PostPairInventory {
    pub(crate) live: Vec<PostCandidate>,
    pub(crate) active: Vec<PostCandidate>,
    pub(crate) non_bypassed: Vec<PostCandidate>,
}

pub(crate) fn enumerate_post_pair_inventory(kirin_root: &Path) -> PostPairInventory {
    let mut out = PostPairInventory::default();
    let now = SystemTime::now();
    let Ok(projects) = crate::pair_commit_budget::read_dir(kirin_root) else {
        return out;
    };
    for project in projects.flatten() {
        if !crate::pair_commit_budget::entry_is_dir(&project) {
            continue;
        }
        let project_dir = project.path();
        let project_uuid = project_dir
            .file_name()
            .and_then(|x| x.to_str())
            .unwrap_or("")
            .to_owned();
        let Ok(instances) = crate::pair_commit_budget::read_dir(&project_dir) else {
            continue;
        };
        let mut has_fresh_owner = false;
        let mut project_active = Vec::new();
        for instance in instances.flatten() {
            if !crate::pair_commit_budget::entry_is_dir(&instance) {
                continue;
            }
            let dir = instance.path();
            let file = dir.join("post.json");
            let Ok((modified, bytes)) =
                crate::pair_commit_budget::read_candidate_with_modified(&file)
            else {
                continue;
            };
            let Some(presence) = crate::watch_snapshot_lease::snapshot_candidate_presence(
                &bytes,
                &dir,
                modified,
                now,
                Duration::from_secs(DISCOVERY_STALE_SECS),
            ) else {
                continue;
            };
            has_fresh_owner |= presence.fresh;
            if dir.file_name().and_then(|x| x.to_str()) == Some(RECORD_SIGNAL_RESERVED_DIR) {
                continue;
            }
            let parsed = match serde_json::from_slice::<PostTmpJson>(&bytes) {
                Ok(parsed) => parsed,
                Err(error) => {
                    log::warn!(
                        "[pairing] skip unparseable post.json {}: {}",
                        file.display(),
                        error
                    );
                    continue;
                }
            };
            let bypassed = parsed.signal_state == "bypassed";
            let candidate = post_candidate_from_parsed(parsed, project_uuid.clone(), file);
            if presence.current_owner || presence.live_fresh {
                out.live.push(candidate.clone());
            }
            if !bypassed {
                out.non_bypassed.push(candidate.clone());
                project_active.push(candidate);
            }
        }
        // Discovery is project-level, not per-candidate freshness. A current but stale row
        // in a shelf with another fresh owner was already visible to the historical active scan.
        if has_fresh_owner {
            out.active.extend(project_active);
        }
    }
    out.live.sort_by(|a, b| a.instance_id.cmp(&b.instance_id));
    out.active.sort_by(|a, b| {
        a.project_uuid
            .cmp(&b.project_uuid)
            .then(a.instance_id.cmp(&b.instance_id))
    });
    out
}
