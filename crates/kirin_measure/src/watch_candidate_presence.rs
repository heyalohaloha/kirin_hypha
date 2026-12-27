//! The owner and freshness evidence for a single already-read role snapshot.
use super::*;

pub(crate) struct CandidatePresence {
    pub(crate) current_owner: bool,
    pub(crate) fresh: bool,
    pub(crate) live_fresh: bool,
}

pub(crate) fn snapshot_candidate_presence(
    bytes: &[u8],
    instance_dir: &Path,
    modified: Option<SystemTime>,
    now: SystemTime,
    max_age: Duration,
) -> Option<CandidatePresence> {
    // A fresh owner-only record may make its project discoverable even when other
    // fields cannot be parsed as a candidate. Retain that shelf fact separately.
    let snapshot: SnapshotOwner = serde_json::from_slice(bytes).ok()?;
    if !snapshot_owner_is_live(instance_dir, &snapshot.watch_owner_id) {
        return None;
    }
    let fresh_at = |instant: SystemTime| {
        modified.is_some_and(|modified| {
            instant
                .duration_since(modified)
                .map(|age| age <= max_age)
                .unwrap_or(true)
        })
    };
    Some(CandidatePresence {
        current_owner: !snapshot.watch_owner_id.is_empty(),
        fresh: fresh_at(now),
        live_fresh: fresh_at(SystemTime::now()),
    })
}
