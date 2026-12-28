//! Non-RT ownership of a persisted instance ID across plug-in modules and host processes.
//!
//! A copied state is a new processor when its restored ID already has a live owner. Lock files
//! are deliberately not unlinked: replacing a locked inode would split the ownership namespace.
use std::fs::{self, File, OpenOptions, TryLockError};
use std::io;
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};
use uuid::Uuid;

#[derive(Debug)]
pub(crate) struct InstanceIdentityLease {
    _file: File,
}

impl InstanceIdentityLease {
    // One exact attempt. Busy is not a failed file or permission check.
    fn try_exact(root: &Path, role: &str, restored: &str) -> io::Result<Option<(String, Self)>> {
        if !matches!(role, "pre" | "post")
            || (!restored.is_empty() && !kirin_measure::is_path_safe_component(restored))
        {
            return Err(io::Error::new(
                io::ErrorKind::InvalidInput,
                "invalid instance identity",
            ));
        }
        let directory = root.join(".instance_identity");
        fs::create_dir_all(&directory)?;
        if !fs::symlink_metadata(&directory)?.file_type().is_dir() {
            return Err(io::Error::new(
                io::ErrorKind::InvalidInput,
                "invalid identity directory",
            ));
        }
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            fs::set_permissions(&directory, fs::Permissions::from_mode(0o700))?;
        }
        let id = if restored.is_empty() {
            Uuid::new_v4().to_string()
        } else {
            restored.into()
        };
        let path = directory.join(format!("{role}_{id}.lease"));
        match fs::symlink_metadata(&path) {
            Ok(meta) if !meta.file_type().is_file() => {
                return Err(io::Error::new(
                    io::ErrorKind::InvalidInput,
                    "invalid identity claim",
                ))
            }
            Err(error) if error.kind() != io::ErrorKind::NotFound => return Err(error),
            _ => {}
        }
        let mut options = OpenOptions::new();
        options.read(true).write(true).create(true).truncate(false);
        #[cfg(unix)]
        {
            use std::os::unix::fs::OpenOptionsExt;
            options.mode(0o600);
        }
        let file = options.open(&path)?;
        if !file.metadata()?.is_file() || !fs::symlink_metadata(&path)?.file_type().is_file() {
            return Err(io::Error::new(
                io::ErrorKind::InvalidInput,
                "invalid identity claim",
            ));
        }
        match file.try_lock() {
            Ok(()) => Ok(Some((id, Self { _file: file }))),
            Err(TryLockError::WouldBlock) => Ok(None),
            Err(TryLockError::Error(error)) => Err(error),
        }
    }

    // Used only after the grace window (new random ID), or for old internal
    // tests of the primitive lock. No restored-ID production call takes this path.
    pub(crate) fn acquire(root: &Path, role: &str, restored: &str) -> io::Result<(String, Self)> {
        if let Some(claim) = Self::try_exact(root, role, restored)? {
            return Ok(claim);
        }
        for _ in 0..16 {
            if let Some(claim) = Self::try_exact(root, role, "")? {
                return Ok(claim);
            }
        }
        Err(io::Error::other(
            "instance identity collision budget exhausted",
        ))
    }

    pub(crate) fn begin_claim(
        root: &Path,
        role: &str,
        restored: &str,
    ) -> io::Result<ClaimProgress> {
        match Self::try_exact(root, role, restored)? {
            Some(claim) => Ok(ClaimProgress::Claimed(claim)),
            None => PendingClone::spawn(root.to_owned(), role.into(), restored.into())
                .map(ClaimProgress::Pending),
        }
    }
}

type ClaimResult = io::Result<(String, InstanceIdentityLease)>;
pub(crate) enum ClaimProgress {
    Claimed((String, InstanceIdentityLease)),
    Pending(Arc<PendingClone>),
}
pub(crate) struct PendingClone {
    result: Mutex<Option<ClaimResult>>,
    #[cfg(test)]
    attempts: std::sync::atomic::AtomicU32,
}
impl PendingClone {
    fn spawn(root: PathBuf, role: String, restored: String) -> io::Result<Arc<Self>> {
        let started = Instant::now();
        let pending = Arc::new(Self {
            result: Mutex::new(None),
            #[cfg(test)]
            attempts: Default::default(),
        });
        let weak = Arc::downgrade(&pending);
        std::thread::Builder::new()
            .name("hypha-identity-claim".into())
            .spawn(move || {
                // The worker never keeps an engine, plugin or claim alive after its owner disappears.
                // No message/host/audio thread waits for this bounded non-RT retry.
                let mut attempts = 0u32;
                loop {
                    std::thread::sleep(Duration::from_millis(50));
                    attempts += 1;
                    let Some(slot) = weak.upgrade() else {
                        break;
                    };
                    #[cfg(test)]
                    slot.attempts
                        .store(attempts, std::sync::atomic::Ordering::Relaxed);
                    let result = match InstanceIdentityLease::try_exact(&root, &role, &restored) {
                        Ok(Some(claim)) => Some(Ok(claim)),
                        Ok(None)
                            if attempts >= 40 && started.elapsed() >= Duration::from_secs(2) =>
                        {
                            Some(InstanceIdentityLease::acquire(&root, &role, ""))
                        }
                        Ok(None) => None,
                        Err(e) => Some(Err(e)),
                    };
                    if let Some(result) = result {
                        if let Ok(mut value) = slot.result.lock() {
                            *value = Some(result);
                        }
                        break;
                    }
                    drop(slot);
                }
            })?;
        Ok(pending)
    }
    pub(crate) fn take_result(&self) -> Option<ClaimResult> {
        self.result.try_lock().ok()?.take()
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::io::{BufRead, Read, Write};
    use std::process::{Command, Stdio};
    use std::sync::{Arc, Barrier};

    #[test]
    fn live_copy_rekeys_but_reopen_keeps_the_saved_identity() {
        let root = tempfile::tempdir().unwrap();
        let saved = "11111111-1111-4111-8111-111111111111";
        let (first, owner) = InstanceIdentityLease::acquire(root.path(), "pre", saved).unwrap();
        let (copied, copy) = InstanceIdentityLease::acquire(root.path(), "pre", saved).unwrap();
        assert_eq!(first, saved);
        assert_ne!(copied, saved);
        assert_ne!(
            copied,
            InstanceIdentityLease::acquire(root.path(), "post", saved)
                .unwrap()
                .0
        );
        drop(owner);
        let (reopened, _owner) = InstanceIdentityLease::acquire(root.path(), "pre", saved).unwrap();
        assert_eq!(reopened, saved);
        drop(copy);
        assert_eq!(
            InstanceIdentityLease::acquire(root.path(), "pre", &copied)
                .unwrap()
                .0,
            copied
        );
    }

    #[test]
    fn concurrent_copies_have_distinct_live_claims() {
        let root = tempfile::tempdir().unwrap();
        let ready = Arc::new(Barrier::new(8));
        let workers: Vec<_> = (0..8)
            .map(|_| {
                let path = root.path().to_owned();
                let ready = Arc::clone(&ready);
                std::thread::spawn(move || {
                    let (id, _owner) =
                        InstanceIdentityLease::acquire(&path, "post", "saved-post").unwrap();
                    ready.wait();
                    id
                })
            })
            .collect();
        let mut ids: Vec<_> = workers
            .into_iter()
            .map(|worker| worker.join().unwrap())
            .collect();
        ids.sort();
        ids.dedup();
        assert_eq!(ids.len(), 8);
    }

    #[test]
    fn io_failure_is_not_a_collision_or_permission_to_publish() {
        let root = tempfile::tempdir().unwrap();
        fs::write(root.path().join(".instance_identity"), b"not a directory").unwrap();
        assert!(InstanceIdentityLease::acquire(root.path(), "pre", "original").is_err());
        assert!(InstanceIdentityLease::acquire(root.path(), "pre", "../escape").is_err());
    }

    #[test]
    fn full_length_safe_identity_and_empty_identity_are_supported() {
        let root = tempfile::tempdir().unwrap();
        let saved = "x".repeat(64);
        assert_eq!(
            InstanceIdentityLease::acquire(root.path(), "pre", &saved)
                .unwrap()
                .0,
            saved
        );
        let (id, _lease) = InstanceIdentityLease::acquire(root.path(), "post", "").unwrap();
        assert!(Uuid::parse_str(&id).is_ok());
    }

    #[test]
    fn child_claim_process() {
        let Some(root) = std::env::var_os("KIRIN_IDENTITY_LEASE_CHILD_ROOT") else {
            return;
        };
        let (id, _lease) =
            InstanceIdentityLease::acquire(Path::new(&root), "pre", "cross-process").unwrap();
        assert_eq!(id, "cross-process");
        println!("LEASE_CHILD_READY");
        std::io::stdout().flush().unwrap();
        let mut byte = [0];
        let _ = std::io::stdin().read_exact(&mut byte);
    }

    #[test]
    fn cross_process_collision_and_abnormal_exit_use_kernel_ownership() {
        let root = tempfile::tempdir().unwrap();
        let mut child = Command::new(std::env::current_exe().unwrap())
            .args([
                "--exact",
                "identity_ffi::instance_identity_lease::tests::child_claim_process",
                "--nocapture",
            ])
            .env("KIRIN_IDENTITY_LEASE_CHILD_ROOT", root.path())
            .stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .spawn()
            .unwrap();
        let mut reader = io::BufReader::new(child.stdout.take().unwrap());
        let mut line = String::new();
        loop {
            line.clear();
            assert_ne!(
                reader.read_line(&mut line).unwrap(),
                0,
                "child did not claim identity"
            );
            if line.contains("LEASE_CHILD_READY") {
                break;
            }
        }
        let (copied, _copy) =
            InstanceIdentityLease::acquire(root.path(), "pre", "cross-process").unwrap();
        assert_ne!(copied, "cross-process");
        child.kill().unwrap();
        child.wait().unwrap();
        assert_eq!(
            InstanceIdentityLease::acquire(root.path(), "pre", "cross-process")
                .unwrap()
                .0,
            "cross-process"
        );
    }
}

#[cfg(test)]
mod delayed_tests {
    use super::*;
    fn begin_pending(root: &Path, role: &str, id: &str) -> Arc<PendingClone> {
        match InstanceIdentityLease::begin_claim(root, role, id).unwrap() {
            ClaimProgress::Pending(p) => p,
            _ => panic!("duplicate must be pending"),
        }
    }
    fn finish(p: &PendingClone) -> (String, InstanceIdentityLease) {
        // Only a guard against hanging: the rule is counted, not timed.
        let deadline = Instant::now() + Duration::from_secs(30);
        loop {
            if let Some(result) = p.take_result() {
                return result.unwrap();
            }
            assert!(
                Instant::now() < deadline,
                "bounded identity retry did not finish"
            );
            std::thread::sleep(Duration::from_millis(5));
        }
    }
    #[test]
    fn n1811_replacement_before_deadline_keeps_original_identity() {
        for disappear in [500, 1900] {
            let root = tempfile::tempdir().unwrap();
            let (_, owner) = InstanceIdentityLease::acquire(root.path(), "pre", "saved").unwrap();
            let start = Instant::now();
            let pending = begin_pending(root.path(), "pre", "saved");
            // Far below the replacement deadline: it did not wait for the owner.
            assert!(start.elapsed() < Duration::from_secs(1));
            std::thread::sleep(Duration::from_millis(disappear));
            drop(owner);
            assert_eq!(finish(&pending).0, "saved");
        }
    }
    #[test]
    fn n1811_continuous_busy_and_aba_are_new_identity() {
        let root = tempfile::tempdir().unwrap();
        let (_, owner) = InstanceIdentityLease::acquire(root.path(), "post", "saved").unwrap();
        let start = Instant::now();
        let pending = begin_pending(root.path(), "post", "saved");
        let (id, _copy) = finish(&pending);
        assert_ne!(id, "saved");
        // Given up only after 2 s and 40 polls 50 ms apart, and at the first such poll.
        assert!(start.elapsed() >= Duration::from_secs(2));
        assert_eq!(
            pending.attempts.load(std::sync::atomic::Ordering::Relaxed),
            40
        );
        // An ABA switch with no observed free poll still keeps the live saved ID unique.
        // This test forces a continuously held kernel lease; the exact relinquish/
        // reacquire schedule is exercised by the separate native fixture.
        drop(owner);
        assert_eq!(
            InstanceIdentityLease::acquire(root.path(), "post", "saved")
                .unwrap()
                .0,
            "saved"
        );
    }
    #[test]
    fn n1811_forty_copy_claims_are_unique_and_abandoned_worker_does_not_retain_identity() {
        let root = tempfile::tempdir().unwrap();
        let (_, owner) = InstanceIdentityLease::acquire(root.path(), "pre", "saved").unwrap();
        let mut workers = Vec::new();
        for _ in 0..40 {
            workers.push(begin_pending(root.path(), "pre", "saved"));
        }
        let claims: Vec<_> = workers.iter().map(|p| finish(p)).collect();
        let ids: std::collections::HashSet<_> = claims.iter().map(|(id, _)| id.clone()).collect();
        assert_eq!(ids.len(), 40);
        assert!(!ids.contains("saved"));
        let abandoned = begin_pending(root.path(), "pre", "saved");
        drop(abandoned);
        drop(owner);
        std::thread::sleep(Duration::from_millis(100));
        assert_eq!(
            InstanceIdentityLease::acquire(root.path(), "pre", "saved")
                .unwrap()
                .0,
            "saved"
        );
    }
}
