// Windows-only spool ownership. No filesystem operations on the audio thread.
use std::fs::{File, Metadata, OpenOptions};
use std::io;
use std::os::windows::fs::{MetadataExt, OpenOptionsExt};
use std::os::windows::io::AsRawHandle;
use std::path::{Path, PathBuf};
use std::time::{Duration, SystemTime};
use windows_sys::Win32::Storage::FileSystem::{
    FileDispositionInfo, SetFileInformationByHandle, DELETE, FILE_ATTRIBUTE_REPARSE_POINT,
    FILE_DISPOSITION_INFO, FILE_FLAG_BACKUP_SEMANTICS, FILE_FLAG_DELETE_ON_CLOSE,
    FILE_FLAG_OPEN_REPARSE_POINT, FILE_READ_ATTRIBUTES, FILE_SHARE_DELETE, FILE_SHARE_READ,
    FILE_SHARE_WRITE,
};

const ROOT_NAME: &str = "kirin-hypha-record-spool";
const LEGACY_AGE: Duration = Duration::from_secs(24 * 60 * 60);
const LEGACY_LIMIT: usize = 32;
const SHARE: u32 = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

fn current_birth() -> u128 {
    // Current process only. An unavailable timestamp still gets a collision-resistant UUID.
    match crate::watch_snapshot_lease::instance_residue::process_state(std::process::id()) {
        crate::watch_snapshot_lease::instance_residue::ProcessState::Alive(Some(birth)) => birth
            .duration_since(SystemTime::UNIX_EPOCH)
            .map_or(0, |elapsed| elapsed.as_nanos()),
        _ => 0,
    }
}

fn new_path(root: &Path, generation: u64, id: u64) -> PathBuf {
    root.join(format!(
        "record-{}-{}-{}-{}-{}.f32le",
        std::process::id(),
        current_birth(),
        generation,
        id,
        uuid::Uuid::new_v4().simple()
    ))
}

pub(super) fn open_spool(root: &Path, generation: u64, id: u64) -> io::Result<(File, File)> {
    open_spool_with_reader(root, generation, id, |path| {
        OpenOptions::new()
            .read(true)
            .share_mode(SHARE)
            .custom_flags(FILE_FLAG_OPEN_REPARSE_POINT)
            .open(path)
    })
}

fn open_spool_with_reader(
    root: &Path,
    generation: u64,
    id: u64,
    open_reader: impl FnOnce(&Path) -> io::Result<File>,
) -> io::Result<(File, File)> {
    let _directory = open_managed_root(root)?;
    let path = new_path(root, generation, id);
    // Open the owner with OS deletion lifetime from creation, not from a later Rust Drop.
    // The separate reader shares deletion and writing, but has its own file position.
    let writer = OpenOptions::new()
        .write(true)
        .create_new(true)
        .share_mode(SHARE)
        .custom_flags(FILE_FLAG_DELETE_ON_CLOSE | FILE_FLAG_OPEN_REPARSE_POINT)
        .open(&path)?;
    let reader = open_reader(&path)?;
    // If reader open fails, writer drops here and the kernel deletes only our new file.
    Ok((writer, reader))
}

fn is_plain(meta: &Metadata) -> bool {
    meta.file_attributes() & FILE_ATTRIBUTE_REPARSE_POINT == 0
}
fn is_old(meta: &Metadata, now: SystemTime) -> bool {
    meta.modified()
        .ok()
        .and_then(|t| now.duration_since(t).ok())
        .is_some_and(|age| age > LEGACY_AGE)
}

fn legacy_name(name: &str) -> bool {
    let Some(stem) = name
        .strip_prefix("record-")
        .and_then(|s| s.strip_suffix(".f32le"))
    else {
        return false;
    };
    let mut fields = stem.split('-');
    let number = |s: &str| !s.is_empty() && s.bytes().all(|b| b.is_ascii_digit());
    let Some(pid) = fields
        .next()
        .filter(|x| number(x))
        .and_then(|x| x.parse::<u32>().ok())
    else {
        return false;
    };
    let Some(generation) = fields
        .next()
        .filter(|x| number(x))
        .and_then(|x| x.parse::<u64>().ok())
    else {
        return false;
    };
    let Some(id) = fields
        .next()
        .filter(|x| number(x))
        .and_then(|x| x.parse::<u64>().ok())
    else {
        return false;
    };
    let _ = generation; // generation zero was not prohibited by the old path builder
    pid != 0 && id != 0 && fields.next().is_none()
}

fn mark_legacy_unused(path: &Path, now: SystemTime) -> bool {
    let Ok(meta) = std::fs::symlink_metadata(path) else {
        return false;
    };
    if !meta.is_file() || !is_plain(&meta) || !is_old(&meta, now) {
        return false;
    }
    // Exclusive no-share open proves no data reader/writer is using the legacy file.
    // OPEN_REPARSE_POINT and handle metadata protect against a changed directory entry.
    // No delete-on-close flag here: validate the opened handle before marking it for deletion.
    let Ok(file) = OpenOptions::new()
        .access_mode(DELETE | FILE_READ_ATTRIBUTES)
        .share_mode(0)
        .custom_flags(FILE_FLAG_OPEN_REPARSE_POINT)
        .open(path)
    else {
        return false;
    };
    let Ok(opened) = file.metadata() else {
        return false;
    };
    if !opened.is_file() || !is_plain(&opened) || !is_old(&opened, now) {
        return false;
    }
    let disposition = FILE_DISPOSITION_INFO { DeleteFile: true };
    // SAFETY: file is an owned, exclusive, validated handle; the Windows API receives
    // exactly the fixed-size disposition struct and marks this handle, not a re-looked-up path.
    let ok = unsafe {
        SetFileInformationByHandle(
            file.as_raw_handle(),
            FileDispositionInfo,
            (&disposition as *const FILE_DISPOSITION_INFO).cast(),
            std::mem::size_of::<FILE_DISPOSITION_INFO>() as u32,
        ) != 0
    };
    drop(file);
    ok
}

fn open_managed_root(root: &Path) -> io::Result<File> {
    let invalid = || io::Error::new(io::ErrorKind::InvalidInput, "invalid Record spool root");
    if root.file_name().and_then(|n| n.to_str()) != Some(ROOT_NAME) {
        return Err(invalid());
    }
    let meta = std::fs::symlink_metadata(root)?;
    if !meta.is_dir() || !is_plain(&meta) {
        return Err(invalid());
    }
    // Hold the managed directory without share-delete during creation/cleanup.
    // Never resolve a reparse root into an arbitrary user-selected target.
    let directory = OpenOptions::new()
        .access_mode(FILE_READ_ATTRIBUTES)
        .share_mode(FILE_SHARE_READ | FILE_SHARE_WRITE)
        .custom_flags(FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT)
        .open(root)?;
    let opened = directory.metadata()?;
    if !opened.is_dir() || !is_plain(&opened) {
        return Err(invalid());
    }
    Ok(directory)
}

pub(super) fn sweep_legacy(root: &Path, now: SystemTime) -> usize {
    let Ok(_directory) = open_managed_root(root) else {
        return 0;
    };
    let Ok(entries) = std::fs::read_dir(root) else {
        return 0;
    };
    let mut removed = 0;
    for entry in entries.take(256).flatten() {
        if removed >= LEGACY_LIMIT {
            break;
        }
        if !entry.file_name().to_str().is_some_and(legacy_name) {
            continue;
        }
        if mark_legacy_unused(&entry.path(), now) {
            removed += 1;
        }
    }
    removed
}

pub(crate) fn sweep_managed_legacy() -> usize {
    sweep_legacy(&std::env::temp_dir().join(ROOT_NAME), SystemTime::now())
}

#[cfg(test)]
#[path = "record_spool_windows_tests.rs"]
mod tests;
