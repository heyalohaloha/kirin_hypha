//! Test-only descriptor experiment using a single synthetic basename under an owned TempDir.
use std::{
    ffi::{CStr, CString},
    fs::{self, File, OpenOptions},
    io::{Read, Write},
    os::{
        fd::{AsRawFd, FromRawFd, OwnedFd},
        unix::{
            ffi::OsStrExt,
            fs::{symlink, MetadataExt, PermissionsExt},
        },
    },
    path::Path,
};
use tempfile::TempDir;

const LIMIT: u64 = 4096;
const NAME: &str = "synthetic-probe.bin";
fn basename() -> &'static CStr {
    c"synthetic-probe.bin"
}
fn uid() -> libc::uid_t {
    unsafe { libc::geteuid() }
}
fn take_fd(raw: libc::c_int) -> Option<OwnedFd> {
    // Only a successful open transfers descriptor ownership to this guard.
    (raw >= 0).then(|| unsafe { OwnedFd::from_raw_fd(raw) })
}
fn checked(fd: &OwnedFd, dir: bool, owner: libc::uid_t) -> Option<()> {
    let mut stat = std::mem::MaybeUninit::<libc::stat>::uninit();
    if unsafe { libc::fstat(fd.as_raw_fd(), stat.as_mut_ptr()) } != 0 {
        return None;
    }
    let stat = unsafe { stat.assume_init() };
    let kind = if dir { libc::S_IFDIR } else { libc::S_IFREG };
    (stat.st_mode & libc::S_IFMT == kind
        && stat.st_uid == owner
        && stat.st_mode & 0o022 == 0
        && (dir || (stat.st_nlink == 1 && stat.st_size >= 0 && stat.st_size as u64 <= LIMIT)))
        .then_some(())
}
fn parent(temp: &TempDir) -> Option<OwnedFd> {
    let path = CString::new(temp.path().as_os_str().as_bytes()).ok()?;
    take_fd(unsafe {
        libc::open(
            path.as_ptr(),
            libc::O_RDONLY | libc::O_DIRECTORY | libc::O_NOFOLLOW | libc::O_CLOEXEC,
        )
    })
}
fn read(temp: &TempDir, name: &CStr, after_validation: impl FnOnce()) -> Option<Vec<u8>> {
    if name != basename() {
        return None;
    }
    let owner = uid();
    let parent = parent(temp)?;
    checked(&parent, true, owner)?;
    let child = take_fd(unsafe {
        libc::openat(
            parent.as_raw_fd(),
            name.as_ptr(),
            libc::O_RDONLY | libc::O_NOFOLLOW | libc::O_NONBLOCK | libc::O_CLOEXEC,
        )
    })?;
    checked(&child, false, owner)?;
    after_validation();
    let mut buf = Vec::new();
    File::from(child)
        .take(LIMIT + 1)
        .read_to_end(&mut buf)
        .ok()?;
    (buf.len() as u64 <= LIMIT).then_some(buf)
}
fn mode(path: &Path, bits: u32) {
    fs::set_permissions(path, fs::Permissions::from_mode(bits)).unwrap();
}
fn fixture() -> TempDir {
    let dir = tempfile::tempdir().unwrap();
    mode(dir.path(), 0o700);
    dir
}
fn write(path: &Path, bytes: &[u8]) {
    fs::write(path, bytes).unwrap();
    mode(path, 0o600);
}

#[test]
fn mac_owned_regular_exact_limit_and_fixed_name() {
    let temp = fixture();
    let child = temp.path().join(NAME);
    write(&child, &[7; LIMIT as usize]);
    assert_eq!(fs::metadata(&child).unwrap().uid(), uid());
    assert_eq!(
        read(&temp, basename(), || {}),
        Some(vec![7; LIMIT as usize])
    );
    let bad = c"../synthetic-probe.bin";
    assert_eq!(read(&temp, bad, || panic!("traversal reached read")), None);
}

#[test]
fn mac_rejects_links_directory_write_modes_owner_and_oversize() {
    let temp = fixture();
    let child = temp.path().join(NAME);
    let other = temp.path().join("other-synthetic.bin");
    write(&other, b"synthetic");
    let reject = || {
        assert_eq!(
            read(&temp, basename(), || panic!("invalid object reached read")),
            None
        )
    };
    symlink(&other, &child).unwrap();
    reject();
    fs::remove_file(&child).unwrap();
    fs::hard_link(&other, &child).unwrap();
    reject();
    fs::remove_file(&child).unwrap();
    fs::create_dir(&child).unwrap();
    reject();
    fs::remove_dir(&child).unwrap();
    write(&child, &[0; LIMIT as usize + 1]);
    reject();
    write(&child, b"synthetic");
    for bits in [0o620, 0o602] {
        mode(&child, bits);
        reject();
    }
    mode(&child, 0o600);
    mode(temp.path(), 0o720);
    reject();
    mode(temp.path(), 0o700);
    // Test the predicate with a different expected UID; no chown or identity change.
    let different = if uid() == 0 { 1 } else { 0 };
    assert_eq!(checked(&parent(&temp).unwrap(), true, different), None);
    assert_eq!(
        checked(
            &OwnedFd::from(File::open(&child).unwrap()),
            false,
            different
        ),
        None
    );
}

#[test]
fn mac_same_checked_fd_survives_name_replacement() {
    let temp = fixture();
    let child = temp.path().join(NAME);
    write(&child, b"verified");
    assert_eq!(
        read(&temp, basename(), || {
            fs::rename(&child, temp.path().join("retired-synthetic.bin")).unwrap();
            write(&child, b"replacement");
        })
        .as_deref(),
        Some(&b"verified"[..])
    );
    assert_eq!(fs::read(&child).unwrap(), b"replacement");
}

#[test]
fn mac_checked_inode_growth_is_still_bounded() {
    let temp = fixture();
    let child = temp.path().join(NAME);
    write(&child, &[9; LIMIT as usize]);
    assert_eq!(
        read(&temp, basename(), || {
            OpenOptions::new()
                .append(true)
                .open(&child)
                .unwrap()
                .write_all(&[0])
                .unwrap();
        }),
        None
    );
}
