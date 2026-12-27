//! Bounded synchronous scans for the automatic commit only. Manual paths are unchanged.
//! A blocked filesystem call cannot be interrupted; we refuse its result on return.
use crate::pre_candidates::pair_preview::budget::{MAX_ENTRIES, MAX_JSON_FILES, MAX_TOTAL_BYTES};
use std::cell::{Cell, RefCell};
use std::fs;
use std::io::{self, Read};
use std::path::Path;
use std::time::{Duration, Instant, SystemTime};

const LIMIT: Duration = Duration::from_millis(100);
/// On a slow disk with a long history the same reads take longer every time, so one fixed limit
/// would refuse the only PRE for ever. Two attempts right after a late one may take this long;
/// if they are late as well, six ordinary ones follow, so the editor never keeps waiting.
const AFTER_LATE: Duration = Duration::from_millis(300);
fn limit(late_in_a_row: u32) -> Duration {
    if matches!(late_in_a_row % 8, 1 | 2) {
        AFTER_LATE
    } else {
        LIMIT
    }
}
#[derive(Default)]
struct Counters {
    entries: usize,
    files: usize,
    bytes: usize,
}
struct Attempt {
    until: Instant,
    counters: Counters,
    exhausted: bool,
    late: bool,
}
thread_local! {
    static LATE_IN_A_ROW: Cell<u32> = const { Cell::new(0) };
    static ACTIVE: RefCell<Option<Attempt>> = const { RefCell::new(None) };
}
pub fn begin() -> bool {
    ACTIVE.with_borrow_mut(|active| {
        if active.is_some() {
            return false;
        }
        *active = Some(Attempt {
            until: Instant::now() + limit(LATE_IN_A_ROW.get()),
            counters: Counters::default(),
            exhausted: false,
            late: false,
        });
        true
    })
}
pub fn end() {
    if let Some(attempt) = ACTIVE.with_borrow_mut(Option::take) {
        LATE_IN_A_ROW.set(if attempt.late {
            LATE_IN_A_ROW.get().wrapping_add(1)
        } else {
            0
        });
    }
}
fn consume(f: impl FnOnce(&mut Counters) -> bool) -> bool {
    ACTIVE.with_borrow_mut(|active| {
        let Some(scope) = active else {
            return true;
        };
        scope.late |= Instant::now() >= scope.until;
        scope.exhausted |= scope.late || !f(&mut scope.counters);
        !scope.exhausted
    })
}
pub fn allowed() -> bool {
    consume(|_| true)
}
fn checked<T>(value: io::Result<T>) -> io::Result<T> {
    let complete = !matches!(&value, Err(e) if e.kind() != io::ErrorKind::NotFound);
    if !complete {
        let _ = consume(|_| false);
    }
    value
}

fn stop() -> io::Error {
    io::Error::new(io::ErrorKind::TimedOut, "automatic pair budget")
}

pub(crate) struct Entries(fs::ReadDir);
impl Iterator for Entries {
    type Item = io::Result<fs::DirEntry>;
    fn next(&mut self) -> Option<Self::Item> {
        if !allowed() {
            return None;
        }
        let item = self.0.next().map(checked);
        let valid = consume(|n| {
            if item.is_none() {
                return true;
            }
            n.entries += 1;
            n.entries < MAX_ENTRIES
        });
        if valid {
            item
        } else {
            None
        }
    }
}
pub(crate) fn read_dir(path: &Path) -> io::Result<Entries> {
    if !allowed() {
        return Err(stop());
    }
    let value = checked(fs::read_dir(path));
    if !allowed() {
        return Err(stop());
    }
    value.map(Entries)
}

/// Whether a listed entry is a directory. The type that came with the listing answers for
/// ordinary files and directories, so a large history costs no extra filesystem call per entry.
/// A link is still resolved, exactly as `Path::is_dir` does.
pub(crate) fn entry_is_dir(entry: &fs::DirEntry) -> bool {
    match entry.file_type() {
        Ok(kind) if !kind.is_symlink() => kind.is_dir(),
        _ => entry.path().is_dir(),
    }
}

/// Only for a role file in a directory already charged by Entries::next.
/// Probe once per visited shelf under the same deadline. A missing sibling
/// is not a JSON open. All other errors still poison this automatic attempt,
/// and a file removed after the probe still costs an open. Nothing is cached
/// between the initial list, ownership check and exact selection.
pub(crate) fn read_candidate(path: &Path) -> io::Result<Vec<u8>> {
    if ACTIVE.with_borrow(|active| active.is_none()) {
        return fs::read(path);
    }
    if !allowed() {
        return Err(stop());
    }
    let probe = checked(fs::symlink_metadata(path));
    if !allowed() {
        return Err(stop());
    }
    probe?;
    read(path)
}

/// Live candidate body and optional legacy mtime from the same opened file.
/// Missing sibling roles do not consume an automatic JSON-open budget.
pub(crate) fn read_candidate_with_modified(
    path: &Path,
) -> io::Result<(Option<SystemTime>, Vec<u8>)> {
    if !allowed() {
        return Err(stop());
    }
    let probe = checked(fs::symlink_metadata(path));
    if !allowed() {
        return Err(stop());
    }
    probe?;
    let mut file = open_counted(path)?;
    let metadata = checked(file.metadata())?;
    // Current-owner presence never requires mtime. Legacy snapshots fail closed without it.
    let modified = metadata.modified().ok();
    let bytes = if ACTIVE.with_borrow(|active| active.is_none()) {
        let mut bytes = Vec::new();
        file.read_to_end(&mut bytes)?;
        bytes
    } else {
        read_counted(file, &metadata)?
    };
    Ok((modified, bytes))
}

pub(crate) fn read(path: &Path) -> io::Result<Vec<u8>> {
    if ACTIVE.with_borrow(|active| active.is_none()) {
        return fs::read(path);
    }
    let file = open_counted(path)?;
    let metadata = checked(file.metadata())?;
    read_counted(file, &metadata)
}

fn open_counted(path: &Path) -> io::Result<fs::File> {
    if !consume(|n| {
        n.files += 1;
        n.files <= MAX_JSON_FILES
    }) {
        return Err(stop());
    }
    let file = checked(fs::File::open(path))?;
    if !allowed() {
        return Err(stop());
    }
    Ok(file)
}

/// Freshness and body must describe the same opened inode. A live automatic
/// scan charges that read against the same budget as an ordinary JSON lookup.
pub(crate) fn read_with_modified(path: &Path) -> io::Result<(SystemTime, Vec<u8>)> {
    let mut file = open_counted(path)?;
    let metadata = checked(file.metadata())?;
    let modified = checked(metadata.modified())?;
    let bytes = if ACTIVE.with_borrow(|active| active.is_none()) {
        let mut bytes = Vec::new();
        file.read_to_end(&mut bytes)?;
        bytes
    } else {
        read_counted(file, &metadata)?
    };
    Ok((modified, bytes))
}

fn read_counted(file: fs::File, metadata: &fs::Metadata) -> io::Result<Vec<u8>> {
    let len = metadata.len();
    if !consume(|n| {
        // Refuse oversized individual or cumulative reads before allocating.
        if len > 65_536 || n.bytes.saturating_add(len as usize) > MAX_TOTAL_BYTES {
            return false;
        }
        n.bytes += len as usize;
        true
    }) {
        return Err(stop());
    }
    let mut bytes = Vec::with_capacity(len as usize);
    checked(file.take(len + 1).read_to_end(&mut bytes))?;
    if !consume(|_| bytes.len() == len as usize) {
        return Err(stop());
    }
    Ok(bytes)
}

pub(crate) fn read_text(path: &Path) -> io::Result<String> {
    let bytes = read(path)?;
    String::from_utf8(bytes).map_err(|err| io::Error::new(io::ErrorKind::InvalidData, err))
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn expired_budget_stops_before_reading_the_next_directory_entry() {
        let dir = tempfile::tempdir().unwrap();
        for name in ["one", "two", "three"] {
            fs::File::create(dir.path().join(name)).unwrap();
        }
        assert!(begin());
        let mut entries = read_dir(dir.path()).unwrap();
        assert!(entries.next().unwrap().is_ok());
        ACTIVE.with_borrow_mut(|state| {
            let attempt = state.as_mut().unwrap();
            assert_eq!(attempt.counters.entries, 1);
            attempt.until = Instant::now();
        });
        assert!(entries.next().is_none());
        assert!(!allowed());
        assert_eq!(
            ACTIVE.with_borrow(|state| state.as_ref().unwrap().counters.entries),
            1
        );
        end();
    }

    #[test]
    fn expired_shared_budget_drops_partial_evidence_and_frees_manual_path_after_end() {
        assert!(begin());
        assert!(consume(|n| {
            n.entries = 40;
            true
        }));
        assert!(!begin()); // Cannot accidentally reset the budget between scans.
        ACTIVE.with_borrow_mut(|active| active.as_mut().unwrap().until = Instant::now());
        assert!(!allowed());
        assert!(!consume(|_| true));
        end();
        assert!(allowed());
    }

    #[test]
    fn only_the_two_attempts_after_a_late_one_may_take_longer() {
        let attempt = |late: bool| {
            let begun = Instant::now();
            assert!(begin());
            let long = ACTIVE.with_borrow_mut(|active| {
                let attempt = active.as_mut().unwrap();
                let long = attempt.until > begun + Duration::from_millis(250);
                attempt.until = begun + Duration::from_secs(if late { 0 } else { 60 });
                long
            });
            assert_eq!(allowed(), !late);
            end();
            long
        };
        let run: Vec<bool> = (0..11).map(|_| attempt(true)).collect();
        let long: Vec<usize> = (0..11).filter(|i| run[*i]).collect();
        assert_eq!(long, [1, 2, 9, 10]);
        // An attempt inside its time, or one refused for its size, starts the count again.
        attempt(false);
        assert!(!attempt(true));
        assert!(attempt(false));
        assert!(!attempt(false));
        assert!(begin());
        assert!(!consume(|_| false));
        end();
        assert!(!attempt(false));
    }

    #[test]
    fn sparse_candidate_shelves_leave_room_for_exact_pair_rechecks() {
        let dir = tempfile::tempdir().unwrap();
        let root = dir.path();
        let instance = root.join("project/pre-1");
        let mut lease = crate::watch_snapshot_lease::WatchSnapshotLease::new();
        lease.bind(&instance).unwrap();
        let host = crate::current_host_process_id();
        let body = serde_json::json!({
            "instance_id": "pre-1", "host_process_id": host,
            "watch_owner_id": lease.owner_id(), "signal_state": "inactive"
        });
        fs::write(instance.join("pre.json"), body.to_string()).unwrap();
        fs::create_dir(root.join("project/other")).unwrap();

        // Opening the very first claim lock can create and sync its directory
        // chain. Set up only that directory with a different identity; the
        // scan must still open pre-1's lock and check its claim for the first
        // time within the shared budget. No ownership evidence is reused.
        use crate::ManualPairSelection::{Available, Uncertain};
        assert_eq!(
            crate::inspect_manual_pair_selection(root, "other", "project", "post-1"),
            Available,
            "initial claim directory setup"
        );
        let inspect = || crate::inspect_manual_pair_selection(root, "pre-1", "project", "post-1");

        // Simulate a sparse scan's tail under the real, unmodified deadline:
        // three coherent PRE reads, each with one owner probe, then one claim lookup.
        let files = || ACTIVE.with_borrow(|a| a.as_ref().unwrap().counters.files);
        assert!(begin());
        let deadline = ACTIVE.with_borrow_mut(|a| {
            let attempt = a.as_mut().unwrap();
            attempt.counters.files = MAX_JSON_FILES - 4;
            attempt.until
        });
        let visible =
            crate::pairing_scope::enumerate_live_pre_pair_choices_for_post_project_in_session(
                root, "project", "session",
            );
        assert_eq!(visible.len(), 1);
        assert_eq!(visible[0].instance_id, "pre-1");
        assert_eq!(files(), MAX_JSON_FILES - 3, "one PRE + live owner probe");
        assert!(
            crate::pair_operation_group::enumerate_owned_post_pair_candidates_for_operation_group(
                root, "project", "session", host,
            )
            .is_empty()
        );
        assert_eq!(
            files(),
            MAX_JSON_FILES - 2,
            "ownership scan + sparse POST shelves"
        );
        let exact = crate::pairing_scope::select_live_pre_pair_choice_by_instance_for_post_project_in_session(
            root, "pre-1", "project", "session",
        );
        assert_eq!(exact.unwrap().0.instance_id, "pre-1");
        assert_eq!(files(), MAX_JSON_FILES - 1, "exact PRE recheck");
        assert!(allowed(), "expired before claim lookup");
        let decision = inspect();
        assert_eq!(
            decision,
            Available,
            "claim lookup: files={}, expired={}, allowed={}",
            files(),
            Instant::now() >= deadline,
            allowed()
        );
        assert_eq!(files(), MAX_JSON_FILES, "last open belongs to the claim");
        assert!(allowed(), "expired at end of scan");
        assert!(read_candidate(&instance.join("pre.json")).is_err());
        assert!(!allowed());
        end();
        assert!(read_candidate(&instance.join("pre.json")).is_ok());

        // The same missing claim must never imply availability if we could
        // not actually inspect it. Check file exhaustion and expiry separately.
        for expired in [false, true] {
            assert!(begin());
            ACTIVE.with_borrow_mut(|a| {
                let attempt = a.as_mut().unwrap();
                if expired {
                    attempt.until = Instant::now();
                } else {
                    attempt.counters.files = MAX_JSON_FILES;
                }
            });
            assert_eq!(inspect(), Uncertain);
            assert!(!allowed());
            assert_eq!(files(), if expired { 0 } else { MAX_JSON_FILES + 1 });
            end();
            assert_eq!(inspect(), Available);
        }
    }

    #[test]
    fn exact_menu_inventory_counts_opened_jsons_without_reopening_owners() {
        for (n, legacy_name_only) in [1usize, 10, 40, 100]
            .into_iter()
            .flat_map(|n| [(n, false), (n, true)])
        {
            let dir = tempfile::tempdir().unwrap();
            let root = dir.path();
            let host = crate::current_host_process_id();
            let mut leases = Vec::new();
            for i in 0..n {
                for role in ["pre", "post"] {
                    let id = format!("{role}-{i:04}");
                    let instance = root.join("project").join(&id);
                    let mut lease = crate::watch_snapshot_lease::WatchSnapshotLease::new();
                    lease.bind(&instance).unwrap();
                    let name = if legacy_name_only {
                        format!("track-{i:04}")
                    } else {
                        "same".to_owned()
                    };
                    let exact = if legacy_name_only {
                        String::new()
                    } else {
                        format!("pre-{i:04}")
                    };
                    let body = serde_json::json!({
                        "instance_id": id, "name": name.clone(), "pair_pre_name": name,
                        "paired_pre_instance_id": exact,
                        "host_process_id": host, "daw_session_id": "session",
                        "watch_owner_id": lease.owner_id(), "signal_state": "active",
                        "t": chrono::Utc::now().to_rfc3339()
                    });
                    fs::write(instance.join(format!("{role}.json")), body.to_string()).unwrap();
                    leases.push(lease);
                }
            }
            assert!(begin());
            // Count opens independently of slow verification storage; production deadline is intact.
            ACTIVE.with_borrow_mut(|state| {
                state.as_mut().unwrap().until = Instant::now() + Duration::from_secs(10)
            });
            let visible =
                crate::pairing_scope::enumerate_live_pre_pair_choices_for_post_project_in_session(
                    root, "project", "session",
                );
            let claims = crate::pair_operation_group::enumerate_owned_post_pair_candidates_for_operation_group(
                root, "project", "session", host);
            let files = ACTIVE.with_borrow(|state| state.as_ref().unwrap().counters.files);
            let ok = allowed();
            end();
            assert!(ok, "budget exhausted for {n}");
            assert_eq!(visible.len(), n);
            assert_eq!(claims.len(), n);
            assert_eq!(
                files,
                3 * n,
                "one standalone PRE list plus PRE and POST ownership inventories"
            );
            drop(leases);
        }
    }

    #[test]
    fn missing_candidates_do_not_hide_io_errors_or_extend_the_deadline() {
        let dir = tempfile::tempdir().unwrap();
        let absent = dir.path().join("pre.json");
        assert!(begin());
        assert_eq!(
            read_candidate(&absent).unwrap_err().kind(),
            io::ErrorKind::NotFound
        );
        assert!(allowed());
        assert_eq!(
            ACTIVE.with_borrow(|a| a.as_ref().unwrap().counters.files),
            0
        );
        ACTIVE.with_borrow_mut(|a| a.as_mut().unwrap().until = Instant::now());
        assert_eq!(
            read_candidate(&absent).unwrap_err().kind(),
            io::ErrorKind::TimedOut
        );
        assert!(!allowed());
        end();

        // A directory at the expected JSON path is not an absent sibling.
        fs::create_dir(&absent).unwrap();
        assert!(begin());
        assert!(read_candidate(&absent).is_err());
        assert!(!allowed());
        end();
    }
}
