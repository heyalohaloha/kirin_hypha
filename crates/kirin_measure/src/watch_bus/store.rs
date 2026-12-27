//! The file itself: created whole, kept open, written at fixed positions.
use std::{
    fs::{self, File, OpenOptions},
    io,
    path::{Path, PathBuf},
};

pub(super) const DIRECTORY: &str = ".watch_bus";

/// An open file of this process. Dropping it closes the handle and removes the name.
pub(super) struct Store {
    file: Option<File>,
    path: PathBuf,
}

/// `<process id>-<32 hex digits>.<suffix>`: only such names are ever read or removed.
pub(super) fn is_name(name: &str, suffix: &str) -> bool {
    name.strip_suffix(suffix)
        .and_then(|stem| stem.strip_suffix('.'))
        .and_then(|stem| stem.split_once('-'))
        .is_some_and(|(process, mark)| {
            process.parse::<u32>().is_ok()
                && mark.len() == 32
                && mark.bytes().all(|b| matches!(b, b'0'..=b'9' | b'a'..=b'f'))
        })
}

#[cfg(windows)]
fn options() -> OpenOptions {
    use std::os::windows::fs::OpenOptionsExt;
    use windows_sys::Win32::Storage::FileSystem::{
        FILE_ATTRIBUTE_TEMPORARY, FILE_SHARE_READ, FILE_SHARE_WRITE,
    };
    let mut options = OpenOptions::new();
    options
        // No delete sharing: a leftover can be removed only once its process is gone.
        .share_mode(FILE_SHARE_READ | FILE_SHARE_WRITE)
        // Lives in the file cache. It has no value after the process ends.
        .attributes(FILE_ATTRIBUTE_TEMPORARY);
    options
}

#[cfg(unix)]
fn options() -> OpenOptions {
    use std::os::unix::fs::OpenOptionsExt;
    let mut options = OpenOptions::new();
    options.mode(0o600);
    options
}

/// Remove files whose process ended without closing them.
fn sweep(folder: &Path, suffix: &str) {
    let Ok(entries) = fs::read_dir(folder) else {
        return;
    };
    for entry in entries.flatten().take(256) {
        let name = entry.file_name();
        let plain = entry.file_type().is_ok_and(|kind| kind.is_file());
        if plain && name.to_str().is_some_and(|name| is_name(name, suffix)) {
            remove_if_abandoned(&entry.path());
        }
    }
}

#[cfg(windows)]
fn remove_if_abandoned(path: &Path) {
    // Fails with a sharing violation while the owner has it open.
    let _ = fs::remove_file(path);
}

#[cfg(unix)]
fn remove_if_abandoned(path: &Path) {
    // The owner holds an advisory lock for as long as it lives.
    let Ok(file) = File::open(path) else {
        return;
    };
    // Held until the name is gone: an owner that locks after this finds its name missing.
    if file.try_lock().is_ok() {
        let _ = fs::remove_file(path);
    }
}

/// Another process may sweep a new file between its creation and its lock.
#[cfg(unix)]
fn kept(file: &File, path: &Path) -> bool {
    use std::os::unix::fs::MetadataExt;
    file.try_lock().is_ok()
        && file
            .metadata()
            .ok()
            .zip(fs::symlink_metadata(path).ok())
            .is_some_and(|(open, named)| (open.dev(), open.ino()) == (named.dev(), named.ino()))
}

#[cfg(windows)]
fn kept(_: &File, _: &Path) -> bool {
    true // No delete sharing: nobody removes it while it is open.
}

impl Store {
    /// `bytes` is the first size. Later writes behind it make the file longer.
    pub(super) fn create(root: &Path, suffix: &str, bytes: u64) -> Option<Self> {
        let folder = root.join(DIRECTORY);
        crate::atomic_file::create_private_dir_all(&folder).ok()?;
        if !fs::symlink_metadata(&folder).ok()?.is_dir() {
            return None;
        }
        sweep(&folder, suffix);
        for _ in 0..3 {
            let mark = uuid::Uuid::new_v4().simple();
            let path = folder.join(format!("{}-{mark}.{suffix}", std::process::id()));
            let file = options().write(true).create_new(true).open(&path).ok()?;
            let own = kept(&file, &path);
            let store = Self {
                file: Some(file),
                path,
            };
            if own {
                store.file.as_ref()?.set_len(bytes).ok()?;
                return Some(store);
            }
        }
        None
    }

    #[cfg(test)]
    pub(super) fn path(&self) -> &Path {
        &self.path
    }

    /// A write that fails leaves an old slot or a torn one. The reader refuses a torn one.
    pub(super) fn write(&self, at: usize, bytes: &[u8]) -> bool {
        self.file
            .as_ref()
            .is_some_and(|file| write_all_at(file, bytes, at as u64).is_ok())
    }
}

impl Drop for Store {
    fn drop(&mut self) {
        // Windows removes a name only after the handle without delete sharing is closed.
        self.file = None;
        let _ = fs::remove_file(&self.path);
    }
}

#[cfg(unix)]
fn write_all_at(file: &File, bytes: &[u8], at: u64) -> io::Result<()> {
    std::os::unix::fs::FileExt::write_all_at(file, bytes, at)
}

#[cfg(windows)]
fn write_all_at(file: &File, mut bytes: &[u8], mut at: u64) -> io::Result<()> {
    while !bytes.is_empty() {
        match std::os::windows::fs::FileExt::seek_write(file, bytes, at)? {
            0 => return Err(io::ErrorKind::WriteZero.into()),
            written => {
                bytes = &bytes[written..];
                at += written as u64;
            }
        }
    }
    Ok(())
}

/// As many bytes as the file has at `at`, up to the length of `out`.
#[cfg(unix)]
pub(super) fn read_at(file: &File, out: &mut [u8], at: u64) -> io::Result<usize> {
    std::os::unix::fs::FileExt::read_at(file, out, at)
}

#[cfg(windows)]
pub(super) fn read_at(file: &File, out: &mut [u8], at: u64) -> io::Result<usize> {
    std::os::windows::fs::FileExt::seek_read(file, out, at)
}

#[cfg(all(test, unix))]
mod tests {
    use super::*;

    #[test]
    fn a_file_swept_before_its_lock_is_not_kept() {
        let root = tempfile::tempdir().unwrap();
        let path = root.path().join("7-00000000000000000000000000000000.bus");
        let make = || options().write(true).create_new(true).open(&path).unwrap();
        let first = make();
        remove_if_abandoned(&path);
        assert!(!path.exists() && !kept(&first, &path));
        // Its name belongs to another file now.
        let second = make();
        assert!(!kept(&first, &path) && kept(&second, &path));
        remove_if_abandoned(&path);
        assert!(path.exists(), "an owner's lock keeps its file");
    }

    #[test]
    fn a_store_is_made_whole_and_leaves_nothing() {
        let root = tempfile::tempdir().unwrap();
        let store = Store::create(root.path(), "bus", 64).unwrap();
        let path = store.path().to_owned();
        assert_eq!(fs::metadata(&path).unwrap().len(), 64);
        drop(store);
        assert!(!path.exists());
    }
}
