//! Runtime ownership for `/tmp/kirin/*/*/{pre,post}.json` watch snapshots.
//!
//! The snapshot path is stable across DAW state restore. Deleting that shared path during an old
//! instance's teardown can therefore delete a newer instance's write. Conversely, leaving it in
//! place makes a normally removed instance look alive until the mtime timeout expires. A unique
//! per-IO-thread lease separates those two lifetimes: snapshots name their writer, and readers
//! accept a current snapshot only while that writer holds an OS file lock. The marker remains a
//! stable rendezvous path, while the kernel lock is released automatically even if the DAW
//! crashes and Rust destructors never run.

use serde::Deserialize;
use std::fs::{self, File, OpenOptions, TryLockError};
use std::io::{self, Write};
use std::path::{Path, PathBuf};
use std::time::{Duration, Instant, SystemTime};
use uuid::Uuid;

#[cfg(unix)]
use std::os::unix::fs::OpenOptionsExt;

#[path = "watch_candidate_presence.rs"]
mod candidate_presence;
pub(crate) use candidate_presence::snapshot_candidate_presence;

const OWNER_DIR: &str = ".watch_owners";
const OWNER_SUFFIX: &str = ".lease";
/// 自分の印の path を見直す間。消された印は持っている file から毎回分かる。path を開いて確かめるのは、
/// 名が付け替えられた時だけに要る。
const PATH_LOOK_PERIOD: Duration = Duration::from_secs(1);

#[path = "watch_marker_name.rs"]
mod marker_name;

/// 閉じた個体と落ちた個体の残りの後片付け（`lib.rs` は行数の上限があるのでここから読む）。
#[path = "instance_residue.rs"]
pub(crate) mod instance_residue;
/// process に 1 つの受け渡しの file（同じ理由でここから読む）。
#[path = "watch_bus/mod.rs"]
pub(crate) mod watch_bus;

#[derive(Debug)]
pub(crate) struct WatchSnapshotLease {
    owner_id: String,
    marker: Option<LeaseMarker>,
    /// 残りの掃除（`instance_residue`）を起動の少し後まで待つための、最初の bind の時刻。
    first_bound: Option<std::time::Instant>,
}

#[derive(Debug)]
struct LeaseMarker {
    path: PathBuf,
    file: File,
    looked: Instant,
}

impl LeaseMarker {
    /// 10 回／秒の tick で path を開かない（たくさん挿すと file の仕事の 1 割を超える）。
    fn still_there(&mut self, now: Instant) -> bool {
        match marker_name::has_name(&self.file) {
            Some(false) => return false,
            Some(true) if now.saturating_duration_since(self.looked) < PATH_LOOK_PERIOD => {
                return true
            }
            _ => {}
        }
        self.looked = now;
        self.path.is_file()
    }
}

impl WatchSnapshotLease {
    pub(crate) fn new() -> Self {
        Self {
            owner_id: Uuid::new_v4().to_string(),
            marker: None,
            first_bound: None,
        }
    }

    pub(crate) fn owner_id(&self) -> &str {
        &self.owner_id
    }

    /// Bind this runtime to the current restored instance directory.
    ///
    /// The new marker is created before the old marker is released. If a DAW changes the restored
    /// instance ID while the IO thread is alive, there is no interval where its next snapshot is
    /// owned by neither directory.
    pub(crate) fn bind(&mut self, instance_dir: &Path) -> io::Result<()> {
        instance_residue::service_startup_sweep(&mut self.first_bound, instance_dir);
        let marker = owner_marker_path(instance_dir, &self.owner_id)
            .ok_or_else(|| io::Error::new(io::ErrorKind::InvalidInput, "invalid watch owner id"))?;
        if self
            .marker
            .as_mut()
            .is_some_and(|current| current.path == marker && current.still_there(Instant::now()))
        {
            return Ok(());
        }

        let owner_dir = marker
            .parent()
            .expect("watch owner marker always has parent");
        crate::atomic_file::create_private_dir_all(owner_dir)?;
        let mut options = OpenOptions::new();
        options.read(true).write(true).create_new(true);
        #[cfg(unix)]
        options.mode(0o600);
        let mut file = options.open(&marker)?;
        if let Err(error) = file.lock() {
            drop(file);
            let _ = fs::remove_file(&marker);
            return Err(error);
        }
        if let Err(error) = file.write_all(b"1").and_then(|()| file.flush()) {
            drop(file);
            let _ = fs::remove_file(&marker);
            return Err(error);
        }

        let old = self.marker.replace(LeaseMarker {
            path: marker,
            file,
            looked: Instant::now(),
        });
        if let Some(old) = old {
            if self
                .marker
                .as_ref()
                .is_some_and(|current| current.path == old.path)
            {
                // The old locked inode was externally unlinked and the same path was recreated.
                // Dropping that old lock is correct; unlinking by path would delete the new marker.
                drop(old.file);
            } else {
                close_released(old, &self.owner_id);
            }
        }
        Ok(())
    }
}

impl Drop for WatchSnapshotLease {
    fn drop(&mut self) {
        if let Some(marker) = self.marker.take() {
            close_released(marker, &self.owner_id);
        }
    }
}

#[derive(Deserialize)]
struct SnapshotOwner {
    #[serde(default)]
    watch_owner_id: String,
}

fn read_snapshot_owner(snapshot_path: &Path) -> Option<(PathBuf, SnapshotOwner)> {
    let bytes = crate::pair_commit_budget::read(snapshot_path).ok()?;
    let snapshot = serde_json::from_slice::<SnapshotOwner>(&bytes).ok()?;
    let instance_dir = snapshot_path.parent()?.to_path_buf();
    Some((instance_dir, snapshot))
}

/// Legacy snapshots without `watch_owner_id` remain mtime-compatible. New snapshots must prove
/// that their exact writer runtime still owns the instance directory. The marker's existence alone
/// is insufficient: a DAW crash can leave the directory entry behind, but it cannot retain the
/// kernel lock after the process closes.
pub(crate) fn snapshot_owner_is_live(instance_dir: &Path, owner_id: &str) -> bool {
    if owner_id.is_empty() {
        return true;
    }
    owner_marker_path(instance_dir, owner_id).is_some_and(|path| marker_lock_is_held(&path))
}

/// Remove valid owner markers whose producer no longer holds its kernel lock. Live marker files
/// are never removed. Returns the number of orphan marker files removed.
#[cfg(test)]
pub(crate) fn sweep_released_owner_markers(instance_dir: &Path) -> usize {
    let owner_dir = instance_dir.join(OWNER_DIR);
    let Ok(entries) = crate::pair_commit_budget::read_dir(&owner_dir) else {
        return 0;
    };

    let mut removed = 0usize;
    for entry in entries.flatten() {
        let Ok(file_type) = entry.file_type() else {
            continue;
        };
        if !file_type.is_file() {
            continue;
        }
        let Some(file_name) = entry.file_name().to_str().map(str::to_owned) else {
            continue;
        };
        let Some(owner_id) = file_name.strip_suffix(OWNER_SUFFIX) else {
            continue;
        };
        if owner_marker_path(instance_dir, owner_id).as_deref() != Some(entry.path().as_path()) {
            continue;
        }
        if marker_lock_is_held(&entry.path()) {
            continue;
        }
        match fs::remove_file(entry.path()) {
            Ok(()) => removed += 1,
            Err(error) if error.kind() == io::ErrorKind::NotFound => {}
            Err(error) => log::debug!(
                "[watch lease] failed to sweep released marker {}: {}",
                entry.path().display(),
                error
            ),
        }
    }
    let _ = fs::remove_dir(&owner_dir);
    removed
}

/// Discovery paths read only a snapshot path, so they use this small owner-only parse rather than
/// duplicating PRE/POST wire schemas.
pub(crate) fn snapshot_file_has_live_owner(snapshot_path: &Path) -> bool {
    let Some((instance_dir, snapshot)) = read_snapshot_owner(snapshot_path) else {
        return false;
    };
    snapshot_owner_is_live(&instance_dir, &snapshot.watch_owner_id)
}

/// Current-schema evidence requires a non-empty lease ID. Legacy snapshots are intentionally not
/// accepted here: freshness alone cannot prove that their producer runtime still exists.
pub(crate) fn snapshot_file_has_current_live_owner(snapshot_path: &Path) -> bool {
    let Some((instance_dir, snapshot)) = read_snapshot_owner(snapshot_path) else {
        return false;
    };
    !snapshot.watch_owner_id.is_empty()
        && snapshot_owner_is_live(&instance_dir, &snapshot.watch_owner_id)
}

/// Pair-choice discovery separates runtime presence from measurement freshness.
///
/// Snapshots produced by current Hypha builds carry a unique owner lease. While that lease is
/// present, the plugin runtime still exists and must remain selectable even if a transient writer
/// failure stopped the JSON timestamp. Legacy snapshots have no lifetime proof, so they retain the
/// bounded mtime rule and cannot remain visible forever.
/// Same-opened snapshot evidence: the candidate scanner already parsed the owner and
/// obtained the legacy timestamp. Do not reopen the JSON or inspect the owner twice.
pub(crate) fn snapshot_parsed_owner_is_live_pair_choice(
    instance_dir: &Path,
    owner_id: &str,
    modified: Option<SystemTime>,
    legacy_max_age: Duration,
) -> bool {
    if !owner_id.is_empty() {
        return snapshot_owner_is_live(instance_dir, owner_id);
    }
    modified.is_some_and(|modified| {
        SystemTime::now()
            .duration_since(modified)
            .map(|age| age <= legacy_max_age)
            .unwrap_or(true)
    })
}

#[cfg(test)]
pub(crate) fn snapshot_file_is_live_pair_choice(
    snapshot_path: &Path,
    legacy_max_age: Duration,
) -> bool {
    let Some((instance_dir, snapshot)) = read_snapshot_owner(snapshot_path) else {
        return false;
    };
    let modified = fs::metadata(snapshot_path)
        .and_then(|meta| meta.modified())
        .ok();
    snapshot_parsed_owner_is_live_pair_choice(
        &instance_dir,
        &snapshot.watch_owner_id,
        modified,
        legacy_max_age,
    )
}

/// Fresh peer evidence requires both a live runtime owner (for current snapshots) and a recently
/// published file. Pair choices can outlive this window, but the blue Paired state cannot.
#[cfg(test)]
pub(crate) fn snapshot_file_is_fresh_runtime_evidence(
    snapshot_path: &Path,
    max_age: Duration,
) -> bool {
    if !snapshot_file_has_current_live_owner(snapshot_path) {
        return false;
    }
    let Ok(modified) = fs::metadata(snapshot_path).and_then(|meta| meta.modified()) else {
        return false;
    };
    SystemTime::now()
        .duration_since(modified)
        .map(|age| age <= max_age)
        .unwrap_or(true)
}

pub(crate) fn owner_marker_path(instance_dir: &Path, owner_id: &str) -> Option<PathBuf> {
    let canonical = Uuid::parse_str(owner_id).ok()?.to_string();
    if canonical != owner_id {
        return None;
    }
    Some(
        instance_dir
            .join(OWNER_DIR)
            .join(format!("{owner_id}{OWNER_SUFFIX}")),
    )
}

fn marker_lock_is_held(marker: &Path) -> bool {
    let file = match OpenOptions::new().read(true).write(true).open(marker) {
        Ok(file) => file,
        Err(error) if error.kind() == io::ErrorKind::NotFound => return false,
        Err(error) => {
            // An inspection failure is not evidence that a producer died. Keep the pair visible
            // and let a later poll retry rather than turning a permission/filesystem issue into a
            // false disconnect.
            log::debug!(
                "[watch lease] failed to open marker {}: {}",
                marker.display(),
                error
            );
            return true;
        }
    };
    match file.try_lock() {
        Err(TryLockError::WouldBlock) => true,
        Ok(()) => {
            let _ = file.unlock();
            false
        }
        Err(TryLockError::Error(error)) => {
            // As above, only a successfully-acquired lock proves that no producer owns it.
            log::debug!(
                "[watch lease] failed to inspect marker lock {}: {}",
                marker.display(),
                error
            );
            true
        }
    }
}

/// 印を外し、この実行体が残す物を片付ける（自分を名乗る snapshot と、持ち主の無い付き物だけ）。
fn close_released(marker: LeaseMarker, owner_id: &str) {
    let instance_dir = marker
        .path
        .parent()
        .and_then(Path::parent)
        .map(Path::to_path_buf);
    release_marker(marker);
    if let Some(instance_dir) = instance_dir {
        instance_residue::close_instance_dir(&instance_dir, owner_id);
    }
}

fn release_marker(marker: LeaseMarker) {
    let LeaseMarker { path, file, .. } = marker;
    drop(file);
    match fs::remove_file(&path) {
        Ok(()) => {}
        Err(error) if error.kind() == io::ErrorKind::NotFound => {}
        Err(error) => log::warn!(
            "[watch lease] failed to remove {}: {}",
            path.display(),
            error
        ),
    }
    if let Some(owner_dir) = path.parent() {
        let _ = fs::remove_dir(owner_dir);
    }
}

#[cfg(test)]
#[path = "instance_close_tests.rs"]
mod close_tests;

#[cfg(test)]
#[path = "watch_snapshot_lease_tests.rs"]
mod tests;
