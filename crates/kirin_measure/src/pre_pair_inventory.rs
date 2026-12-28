//! One PRE inventory, retaining the explicit live and strict legacy Arm projections.
use super::*;

pub(crate) struct PreArmRow {
    pub(crate) candidate: PreCandidate,
    pub(crate) t: Option<String>,
}

#[derive(Default)]
pub(crate) struct PrePairInventory {
    pub(crate) live: Vec<PreCandidate>,
    pub(crate) active: Vec<PreArmRow>,
    pub(crate) fresh_projects: Vec<PathBuf>,
}

pub(crate) fn enumerate_pre_pair_inventory(kirin_root: &Path) -> PrePairInventory {
    let mut out = PrePairInventory::default();
    let now = std::time::SystemTime::now();
    let Ok(projects) = crate::pair_commit_budget::read_dir(kirin_root) else {
        return out;
    };
    for project in projects.flatten() {
        if !crate::pair_commit_budget::entry_is_dir(&project) {
            continue;
        }
        let project_dir = project.path();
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
            let file = dir.join("pre.json");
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
                Duration::from_secs(crate::pre_discovery::DISCOVERY_STALE_SECS),
            ) else {
                continue;
            };
            has_fresh_owner |= presence.fresh;
            if dir.file_name().and_then(|x| x.to_str()) == Some(RECORD_SIGNAL_RESERVED_DIR) {
                continue;
            }
            let parsed = match serde_json::from_slice::<PreTmpJson>(&bytes) {
                Ok(parsed) => parsed,
                Err(error) => {
                    log::warn!(
                        "[pairing] skip unparseable pre.json {}: {}",
                        file.display(),
                        error
                    );
                    continue;
                }
            };
            let bypassed = parsed.signal_state.as_deref() == Some("bypassed");
            let t = parsed.t.as_str().map(str::to_owned);
            let candidate = pre_candidate_from_parsed(parsed, file);
            if presence.current_owner || presence.live_fresh {
                out.live.push(candidate.clone());
            }
            if !bypassed {
                project_active.push(PreArmRow { candidate, t });
            }
        }
        if has_fresh_owner {
            out.fresh_projects.push(project_dir);
            out.active.extend(project_active);
        }
    }
    out.live.sort_by(|a, b| a.instance_id.cmp(&b.instance_id));
    out.active.sort_by(|a, b| {
        a.candidate
            .path
            .parent()
            .and_then(Path::parent)
            .cmp(&b.candidate.path.parent().and_then(Path::parent))
            .then(a.candidate.instance_id.cmp(&b.candidate.instance_id))
    });
    out.fresh_projects.sort();
    out
}
