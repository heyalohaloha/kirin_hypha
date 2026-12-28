//! The temporary folder that every Kirin process of this user shares.
//!
//! On Apple silicon, Logic (and GarageBand's helper) runs Audio Units in Apple's
//! `AUHostingServiceXPC_arrow`, whose own temporary folder is `…/T/AUHostingService/`. Kirin OS and
//! a Hypha of another DAW use `…/T/`, so the values and the "someone is looking" marks never met
//! (new Mac, Logic 13.0.1, 12-26). The helper may write to `…/T/`; there Hypha uses it as well.
//! Every other process, and every other platform, keeps its own temporary folder.

use std::path::{Path, PathBuf};
use std::sync::OnceLock;

/// Read once: the answer cannot change while the process lives, and it is asked for on every tick.
pub(super) fn shared_temp_dir() -> PathBuf {
    static DIR: OnceLock<PathBuf> = OnceLock::new();
    DIR.get_or_init(|| choose(std::env::temp_dir(), usable))
        .clone()
}

fn choose(own: PathBuf, usable: impl Fn(&Path) -> bool) -> PathBuf {
    match user_temp_of_au_helper(&own) {
        Some(shared) if usable(shared) => shared.to_path_buf(),
        _ => own,
    }
}

/// `…/T` when `own` is the folder macOS gives one of its Audio Unit helpers inside it.
fn user_temp_of_au_helper(own: &Path) -> Option<&Path> {
    if !cfg!(target_os = "macos") {
        return None;
    }
    let name = own.file_name()?.to_str()?;
    let user = own.parent()?;
    let helper = matches!(
        name,
        "AUHostingService"
            | "AUHostingServiceXPC"
            | "AUHostingServiceXPC_arrow"
            | "AUHostingCompatibilityService"
    );
    (helper && user.file_name()? == "T").then_some(user)
}

/// The helper runs in a sandbox. Do there what the writers do (a folder, a file, a lock, a new
/// name) before moving in: a folder it may not write to would separate PRE from POST as well.
fn usable(user_temp: &Path) -> bool {
    let folder = user_temp.join("kirin");
    // Twice: a Mac that slept in the middle of the first try may find it tidied away as a left one.
    match probe(&folder).or_else(|_| probe(&folder)) {
        Ok(()) => true,
        Err(error) => {
            log::warn!("[storage] the shared temporary folder is not writable: {error}");
            false
        }
    }
}

const PROBE: &str = ".hypha-probe-";
const PROBE_TEXT: &[u8] = b"kirin";
/// Locked from the moment it exists until the probe has been tidied up: who holds it owns the folder.
const PROBE_LOCK: &str = "own";
/// Written under the first name, then renamed to the second: only a complete text ever has the second.
const PROBE_FILES: [&str; 2] = ["a", "b"];

fn probe(folder: &Path) -> std::io::Result<()> {
    crate::atomic_file::create_private_dir_all(folder)?;
    forget_old_probes(folder);
    let own = folder.join(format!("{PROBE}{}", uuid::Uuid::new_v4()));
    create_new_private_dir(&own)?;
    let name = own.join(PROBE_LOCK);
    let lock = std::fs::File::create_new(&name).inspect_err(|_| {
        let _ = std::fs::remove_dir(&own);
    })?;
    match lock.try_lock() {
        Ok(()) => {}
        // Somebody tidying up took it for a left one: the folder is theirs now, nothing in it is touched.
        Err(std::fs::TryLockError::WouldBlock) => {
            return Err(std::io::Error::other("the probe was taken away"))
        }
        // No locks here. Only the empty file just made goes again, and only while it is still the one at that name.
        Err(std::fs::TryLockError::Error(error)) => {
            if is_file_at(&lock, &name) && lock.metadata().is_ok_and(|file| file.len() == 0) {
                let _ = remove_probe(&own, lock, &[]);
            }
            return Err(error);
        }
    }
    // After a long pause the name may lead to another folder, made by somebody else.
    if cfg!(unix) && !is_file_at(&lock, &name) {
        return Err(std::io::Error::other("the probe was taken away"));
    }
    let mut made = None;
    let tried = write_and_read_back(&own, &mut made);
    let _ = remove_probe(&own, lock, made.as_slice());
    tried
}

/// The folder of one probe: a new one, never one that is already there.
fn create_new_private_dir(path: &Path) -> std::io::Result<()> {
    #[cfg_attr(not(unix), allow(unused_mut))]
    let mut builder = std::fs::DirBuilder::new();
    #[cfg(unix)]
    std::os::unix::fs::DirBuilderExt::mode(&mut builder, 0o700);
    builder.create(path)
}

/// `made`: the name this attempt's own file has now. Only that one is taken away again.
fn write_and_read_back(own: &Path, made: &mut Option<&'static str>) -> std::io::Result<()> {
    let [first, second] = PROBE_FILES.map(|name| own.join(name));
    let mut file = std::fs::File::create_new(&first)?;
    *made = Some(PROBE_FILES[0]);
    std::io::Write::write_all(&mut file, PROBE_TEXT)?;
    drop(file);
    if second.try_exists()? {
        return Err(std::io::Error::other("the second name is taken"));
    }
    std::fs::rename(&first, &second)?;
    *made = Some(PROBE_FILES[1]);
    match std::fs::read(&second)? == PROBE_TEXT {
        true => Ok(()),
        false => Err(std::io::Error::other("another text came back")),
    }
}

/// By name: the files given, the lock last, and the folder only when that leaves it empty.
fn remove_probe(probe: &Path, lock: std::fs::File, files: &[&str]) -> std::io::Result<()> {
    for name in files {
        let _ = std::fs::remove_file(probe.join(name));
    }
    std::fs::remove_file(probe.join(PROBE_LOCK))?;
    drop(lock); // Windows lets the name go only with the last handle
    std::fs::remove_dir(probe)
}

/// A probe lives for milliseconds. One that a stopped process left behind is taken away after an hour,
/// and only when it is recognisably a probe: Hypha's name with a UUID, and nothing in it but the probe's
/// own small files, not in use. Anything else in the shared folder is somebody's and stays.
fn forget_old_probes(folder: &Path) {
    for entry in std::fs::read_dir(folder).into_iter().flatten().flatten() {
        let name = entry.file_name();
        let ours = name
            .to_str()
            .and_then(|n| n.strip_prefix(PROBE))
            .is_some_and(|id| uuid::Uuid::try_parse(id).is_ok());
        if ours && entry.metadata().is_ok_and(|m| m.is_dir() && old(&m)) {
            let _ = take_probe_away(&entry.path());
        }
    }
}

fn old(m: &std::fs::Metadata) -> bool {
    m.modified()
        .is_ok_and(|t| t.elapsed().is_ok_and(|a| a.as_secs() > 3_600))
}

/// The lock first, then the look, then the removal, all under that one lock. A folder without it (its
/// maker may be between the two steps) and one whose lock cannot be shown to be the file at that name
/// stay: a small folder left over costs nothing, one taken from a running Hypha would.
fn take_probe_away(probe: &Path) -> std::io::Result<()> {
    let refused = || std::io::Error::other("not a probe that was left behind");
    let name = probe.join(PROBE_LOCK);
    let lock = std::fs::File::open(&name)?;
    lock.try_lock()?;
    if !old(&lock.metadata()?) || !is_file_at(&lock, &name) {
        return Err(refused());
    }
    for entry in std::fs::read_dir(probe)? {
        let entry = entry?;
        let meta = entry.metadata()?; // of the entry itself, never of what a link points to
        if !meta.is_file() || meta.len() > PROBE_TEXT.len() as u64 || !old(&meta) {
            return Err(refused());
        }
        let text = std::fs::read(entry.path())?;
        let ours = match entry.file_name().to_str() {
            Some(PROBE_LOCK) => text.is_empty(),
            Some("a") => PROBE_TEXT.starts_with(&text),
            Some("b") => text == PROBE_TEXT,
            _ => false,
        };
        if !ours {
            return Err(refused());
        }
    }
    remove_probe(probe, lock, &PROBE_FILES)
}

/// The open file is the one the name leads to now, not one that was removed or replaced meanwhile.
#[cfg(unix)]
fn is_file_at(file: &std::fs::File, name: &Path) -> bool {
    use std::os::unix::fs::MetadataExt;
    let (Ok(open), Ok(named)) = (file.metadata(), std::fs::symlink_metadata(name)) else {
        return false;
    };
    named.is_file() && (open.dev(), open.ino()) == (named.dev(), named.ino())
}

/// Only a Mac has the helper, so no other platform leaves a probe behind.
#[cfg(not(unix))]
fn is_file_at(_file: &std::fs::File, _name: &Path) -> bool {
    false
}

#[cfg(test)]
mod tests {
    use super::*;

    const USER: &str = "/var/folders/y9/abc0000gn/T";

    #[cfg(target_os = "macos")]
    #[test]
    fn an_audio_unit_helper_meets_kirin_os_in_the_users_folder() {
        for helper in [
            "AUHostingService",
            "AUHostingService/",
            "AUHostingCompatibilityService",
        ] {
            let own = PathBuf::from(format!("{USER}/{helper}"));
            assert_eq!(
                choose(own.clone(), |_| true),
                PathBuf::from(USER),
                "{helper}"
            );
            assert_eq!(
                choose(own.clone(), |_| false),
                own,
                "refused by the sandbox: {helper}"
            );
        }
    }

    #[test]
    fn every_other_process_keeps_its_own_folder() {
        for own in [
            USER.to_owned(),
            format!("{USER}/"),
            format!("{USER}/com.apple.garageband10"),
            "/private/var/containers/com.apple.garageband10/Data/tmp".to_owned(),
            "/private/tmp/AUHostingService".to_owned(),
            format!("{USER}/AUHostingServiceBackup"),
            "/tmp".to_owned(),
            "/".to_owned(),
        ] {
            let own = PathBuf::from(own);
            assert_eq!(choose(own.clone(), |_| true), own);
        }
    }

    #[test]
    fn usable_makes_the_folder_and_refuses_one_it_cannot_make() {
        let root = tempfile::tempdir().unwrap();
        assert!(usable(root.path()));
        assert!(root.path().join("kirin").is_dir());
        assert!(usable(root.path()), "a second look finds it");
        let left = std::fs::read_dir(root.path().join("kirin")).unwrap();
        assert_eq!(left.count(), 0, "the look leaves nothing behind");
        std::fs::write(root.path().join("file"), b"x").unwrap();
        assert!(!usable(&root.path().join("file")));
    }

    #[cfg(unix)]
    #[test]
    fn only_a_probe_left_behind_is_taken_away() {
        let folder = tempfile::tempdir().unwrap();
        let hours_ago = std::time::SystemTime::now() - std::time::Duration::from_secs(7_200);
        let ago = |path: &Path| {
            let file = std::fs::File::open(path).unwrap();
            file.set_modified(hours_ago).unwrap();
        };
        let make = |name: &str, files: &[(&str, &[u8])], old_files: bool| {
            let dir = folder.path().join(name);
            std::fs::create_dir(&dir).unwrap();
            for (file, text) in files {
                std::fs::write(dir.join(file), text).unwrap();
                if old_files {
                    ago(&dir.join(file));
                }
            }
            ago(&dir);
            dir
        };
        let probe = || format!("{PROBE}{}", uuid::Uuid::new_v4());
        const LOCK: (&str, &[u8]) = (PROBE_LOCK, b"");
        let gone = [
            make(&probe(), &[LOCK], true),
            make(&probe(), &[LOCK, ("a", b"")], true),
            make(&probe(), &[LOCK, ("a", b"kir")], true),
            make(&probe(), &[LOCK, ("b", PROBE_TEXT)], true),
        ];
        let locked = make(&probe(), &[LOCK, ("a", PROBE_TEXT)], true);
        let in_use = std::fs::File::open(locked.join(PROBE_LOCK)).unwrap();
        in_use.lock().unwrap();
        let young = folder.path().join(probe());
        std::fs::create_dir(&young).unwrap();
        let stays = [
            locked,
            young,
            make(&probe(), &[LOCK, ("a", PROBE_TEXT)], false),
            make(
                &probe(),
                &[LOCK, ("a", PROBE_TEXT), ("song.wav", b"x")],
                true,
            ),
            make(&probe(), &[], true), // its maker may be about to lock it
            make(&probe(), &[("a", PROBE_TEXT)], true),
            make(&probe(), &[(PROBE_LOCK, b"x")], true),
            make(&probe(), &[LOCK, ("a", b"other")], true),
            make(&probe(), &[LOCK, ("b", b"kir")], true),
            make(&probe(), &[LOCK, ("a", b"kirin and more")], true),
            make(&format!("{PROBE}backup"), &[LOCK, ("a", PROBE_TEXT)], true),
            make(".probe-backup", &[LOCK, ("a", PROBE_TEXT)], true),
            make("session", &[("post.json", b"{}")], true),
        ];
        forget_old_probes(folder.path());
        assert!(gone.iter().all(|p| !p.exists()), "{gone:?}");
        for path in &stays {
            assert!(path.is_dir(), "{path:?}");
        }
        for kept in ["song.wav", "a", PROBE_LOCK] {
            assert!(stays[3].join(kept).is_file(), "{kept}");
        }
    }

    #[test]
    fn a_file_the_probe_did_not_make_stays() {
        let folder = tempfile::tempdir().unwrap();
        let theirs = folder.path().join(PROBE_FILES[0]);
        std::fs::write(&theirs, b"theirs").unwrap();
        let mut made = None;
        assert!(write_and_read_back(folder.path(), &mut made).is_err() && made.is_none());
        let lock = std::fs::File::create_new(folder.path().join(PROBE_LOCK)).unwrap();
        assert!(remove_probe(folder.path(), lock, &[]).is_err(), "not empty");
        assert_eq!(std::fs::read(&theirs).unwrap(), b"theirs");
        std::fs::remove_file(&theirs).unwrap();
        // The second name is somebody else's: only the first, which is the probe's own, goes again.
        let second = folder.path().join(PROBE_FILES[1]);
        std::fs::write(&second, b"theirs").unwrap();
        assert!(write_and_read_back(folder.path(), &mut made).is_err());
        assert_eq!(made, Some(PROBE_FILES[0]));
        let lock = std::fs::File::create_new(folder.path().join(PROBE_LOCK)).unwrap();
        assert!(remove_probe(folder.path(), lock, made.as_slice()).is_err());
        assert!(!theirs.exists() && std::fs::read(&second).unwrap() == b"theirs");
        std::fs::remove_file(&second).unwrap();
        assert!(write_and_read_back(folder.path(), &mut made).is_ok());
        assert_eq!(made, Some(PROBE_FILES[1]));
        // And a folder that is already there is never taken for a probe's.
        assert!(create_new_private_dir(folder.path()).is_err());
    }

    /// A Mac may sleep for hours in the middle of a probe. The lock is what the sweeper goes by, so it
    /// has to be the file at that name, and a sweeper that got there first makes the probe start again.
    #[cfg(unix)]
    #[test]
    fn a_lock_on_a_file_that_was_replaced_is_no_lock() {
        let folder = tempfile::tempdir().unwrap();
        let name = folder.path().join(PROBE_LOCK);
        let first = std::fs::File::create_new(&name).unwrap();
        assert!(is_file_at(&first, &name));
        std::fs::remove_file(&name).unwrap();
        assert!(!is_file_at(&first, &name), "removed");
        let second = std::fs::File::create_new(&name).unwrap();
        assert!(!is_file_at(&first, &name) && is_file_at(&second, &name));
        std::fs::remove_file(&name).unwrap();
        std::os::unix::fs::symlink(folder.path().join("elsewhere"), &name).unwrap();
        assert!(!is_file_at(&second, &name), "a link is not the lock");
    }
}
