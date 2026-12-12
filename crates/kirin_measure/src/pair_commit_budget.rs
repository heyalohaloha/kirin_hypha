//! Bounded synchronous scans for the automatic commit only. Manual paths are unchanged.
//! A blocked filesystem call cannot be interrupted; we refuse its result on return.
use crate::pre_candidates::pair_preview::budget::{MAX_ENTRIES, MAX_JSON_FILES, MAX_TOTAL_BYTES};
use std::cell::RefCell;
use std::fs;
use std::io::{self, Read};
use std::path::Path;
use std::time::{Duration, Instant, SystemTime};

const LIMIT: Duration = Duration::from_millis(100);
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
}
thread_local! {
    static ACTIVE: RefCell<Option<Attempt>> = const { RefCell::new(None) };
}
pub fn begin() -> bool {
    ACTIVE.with_borrow_mut(|active| {
        if active.is_some() {
            return false;
        }
        *active = Some(Attempt {
            until: Instant::now() + LIMIT,
            counters: Counters::default(),
            exhausted: false,
        });
        true
    })
}
pub fn end() {
    ACTIVE.with_borrow_mut(|active| *active = None);
}
fn consume(f: impl FnOnce(&mut Counters) -> bool) -> bool {
    ACTIVE.with_borrow_mut(|active| {
        let Some(scope) = active else {
            return true;
        };
        scope.exhausted |= Instant::now() >= scope.until || !f(&mut scope.counters);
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
}
