//! Same-descriptor read for a single, private, local Watch parent's request.
use std::path::Path;

pub(super) struct OwnedRequest(Vec<u8>);
impl OwnedRequest {
    pub(super) fn as_bytes(&self) -> &[u8] {
        &self.0
    }
}

#[cfg(target_os = "macos")]
pub(super) fn probe_owned(
    watch_path: &Path,
    instance: &str,
    on_reader_enter: impl FnOnce(),
) -> Option<Option<OwnedRequest>> {
    use std::ffi::CString;
    use std::fs::File;
    use std::io::Read;
    use std::os::fd::{AsRawFd, FromRawFd, OwnedFd};
    use std::os::unix::ffi::OsStrExt;
    let max = super::request::MAX_BYTES;
    if instance.is_empty()
        || instance.len() > 80
        || !instance
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || b == b'_' || b == b'-')
    {
        return None;
    }

    fn take_fd(raw: libc::c_int) -> Option<OwnedFd> {
        (raw >= 0).then(|| unsafe { OwnedFd::from_raw_fd(raw) })
    }
    fn stat(fd: &OwnedFd) -> Option<libc::stat> {
        let mut result = std::mem::MaybeUninit::uninit();
        (unsafe { libc::fstat(fd.as_raw_fd(), result.as_mut_ptr()) } == 0)
            .then(|| unsafe { result.assume_init() })
    }
    let path = CString::new(watch_path.parent()?.as_os_str().as_bytes()).ok()?;
    let parent = take_fd(unsafe {
        libc::open(
            path.as_ptr(),
            libc::O_RDONLY | libc::O_DIRECTORY | libc::O_NOFOLLOW | libc::O_CLOEXEC,
        )
    })?;
    let owner = unsafe { libc::geteuid() };
    let dir = stat(&parent)?;
    if dir.st_mode & libc::S_IFMT != libc::S_IFDIR
        || dir.st_uid != owner
        || dir.st_mode & 0o022 != 0
    {
        return None;
    }
    let mut volume = std::mem::MaybeUninit::<libc::statfs>::uninit();
    if unsafe { libc::fstatfs(parent.as_raw_fd(), volume.as_mut_ptr()) } != 0
        || unsafe { volume.assume_init() }.f_flags & libc::MNT_LOCAL as u32 == 0
    {
        return None;
    }
    // A private parent with no admissible child is distinct from an unproven parent.
    Some((|| {
        let name = CString::new(format!("link_request.{instance}.json")).ok()?;
        on_reader_enter();
        let child = take_fd(unsafe {
            libc::openat(
                parent.as_raw_fd(),
                name.as_ptr(),
                libc::O_RDONLY | libc::O_NOFOLLOW | libc::O_NONBLOCK | libc::O_CLOEXEC,
            )
        })?;
        let file = stat(&child)?;
        if file.st_mode & libc::S_IFMT != libc::S_IFREG
            || file.st_nlink != 1
            || file.st_uid != owner
            || file.st_mode & 0o022 != 0
            || file.st_size < 0
            || file.st_size as u64 > max as u64
        {
            return None;
        }
        let mut bytes = Vec::new();
        File::from(child)
            .take(max as u64 + 1)
            .read_to_end(&mut bytes)
            .ok()?;
        (bytes.len() <= max).then_some(OwnedRequest(bytes))
    })())
}

#[cfg(not(target_os = "macos"))]
pub(super) fn probe_owned(
    _watch_path: &Path,
    _instance: &str,
    _on_reader_enter: impl FnOnce(),
) -> Option<Option<OwnedRequest>> {
    // No reverse capability until an equivalent same-owner, same-handle adapter is proven.
    None
}

#[cfg(target_os = "macos")]
pub(super) const SUPPORTED: bool = true;
#[cfg(not(target_os = "macos"))]
pub(super) const SUPPORTED: bool = false;

#[cfg(all(test, target_os = "macos"))]
mod tests {
    use super::*;
    use std::fs;
    use std::os::unix::fs::{symlink, PermissionsExt};
    fn read_owned(path: &Path, instance: &str) -> Option<OwnedRequest> {
        probe_owned(path, instance, || {}).flatten()
    }

    #[test]
    fn mac_product_reader_checks_private_parent_and_limits() {
        let temp = tempfile::tempdir().unwrap();
        let watch_path = temp.path().join("synthetic-watch.json");
        let request_path = temp.path().join("link_request.test_instance.json");
        let target = temp.path().join("synthetic-other.json");
        fs::write(&target, [9; 4096]).unwrap();
        fs::set_permissions(&target, fs::Permissions::from_mode(0o600)).unwrap();
        symlink(&target, &request_path).unwrap();
        assert!(read_owned(&watch_path, "test_instance").is_none());
        fs::remove_file(&request_path).unwrap();
        fs::hard_link(&target, &request_path).unwrap();
        assert!(read_owned(&watch_path, "test_instance").is_none());
        fs::remove_file(&target).unwrap();
        assert_eq!(
            read_owned(&watch_path, "test_instance").unwrap().as_bytes(),
            &[9; 4096]
        );
        assert!(read_owned(&watch_path, "../test_instance").is_none());
        fs::set_permissions(temp.path(), fs::Permissions::from_mode(0o722)).unwrap();
        assert!(read_owned(&watch_path, "test_instance").is_none());
        fs::set_permissions(temp.path(), fs::Permissions::from_mode(0o700)).unwrap();
        fs::write(&request_path, [0; 4097]).unwrap();
        assert!(read_owned(&watch_path, "test_instance").is_none());
    }
}
