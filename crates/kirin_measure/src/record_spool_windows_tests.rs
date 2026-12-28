use super::*;
use std::io::{Read, Seek, SeekFrom, Write};
fn root() -> (tempfile::TempDir, PathBuf) {
    let tmp = tempfile::tempdir().unwrap();
    let root = tmp.path().join(ROOT_NAME);
    std::fs::create_dir(&root).unwrap();
    (tmp, root)
}
fn named(root: &Path, name: &str, time: SystemTime) -> PathBuf {
    let path = root.join(name);
    let f = File::create(&path).unwrap();
    f.set_modified(time).unwrap();
    path
}

#[test]
fn current_spool_keeps_independent_positions_and_cleans_on_both_handles_close() {
    let (_tmp, root) = root();
    let (mut writer, mut reader) = open_spool(&root, 7, 1).unwrap();
    writer.write_all(b"abcd").unwrap();
    writer.flush().unwrap();
    let mut two = [0; 2];
    reader.read_exact(&mut two).unwrap();
    assert_eq!(&two, b"ab");
    writer.write_all(b"ef").unwrap();
    writer.flush().unwrap();
    reader.seek(SeekFrom::Start(0)).unwrap();
    let mut got = Vec::new();
    reader.read_to_end(&mut got).unwrap();
    assert_eq!(&got, b"abcdef");
    drop(writer);
    drop(reader);
    assert_eq!(std::fs::read_dir(&root).unwrap().count(), 0);
}

#[test]
fn failed_reader_open_does_not_leave_created_file() {
    let (_tmp, root) = root();
    let unrelated = root.join("preserve");
    std::fs::write(&unrelated, b"keep").unwrap();
    let r = open_spool_with_reader(&root, 7, 1, |_| {
        Err(io::Error::new(io::ErrorKind::PermissionDenied, "fixture"))
    });
    assert!(r.is_err());
    assert_eq!(std::fs::read_dir(&root).unwrap().count(), 1);
    assert_eq!(std::fs::read(&unrelated).unwrap(), b"keep");
}

#[test]
fn bounded_legacy_sweep_leaves_live_fresh_and_unknown() {
    let (_tmp, root) = root();
    let now = SystemTime::now();
    let old = now - Duration::from_secs(25 * 60 * 60);
    for n in 1..=35 {
        named(&root, &format!("record-123-7-{n}.f32le"), old);
    }
    let fresh = named(&root, "record-124-7-1.f32le", now);
    let unknown = named(&root, "not-record-124-7-2.f32le", old);
    let live = named(&root, "record-125-7-1.f32le", old);
    let hold = OpenOptions::new()
        .read(true)
        .share_mode(FILE_SHARE_READ)
        .open(&live)
        .unwrap();
    assert_eq!(sweep_legacy(&root, now), 32);
    assert!(fresh.exists() && unknown.exists() && live.exists());
    assert_eq!(sweep_legacy(&root, now), 3);
    drop(hold);
    assert!(live.exists());
    assert_eq!(sweep_legacy(&root, now), 1);
    assert!(fresh.exists() && unknown.exists() && !live.exists());
}

#[test]
fn owned_child_fixture() {
    let Some(root) = std::env::var_os("KIRIN_H759_OWNED_CHILD_ROOT").map(PathBuf::from) else {
        return;
    };
    if root.file_name().and_then(|n| n.to_str()) != Some(ROOT_NAME)
        || !root.join("test-owned-child").is_file()
    {
        std::process::exit(3);
    }
    let (mut writer, _reader) = open_spool(&root, 47, 1).unwrap();
    writer.write_all(b"owned child").unwrap();
    writer.flush().unwrap();
    std::fs::write(root.join("test-owned-child"), b"child-started-before-exit").unwrap();
    // Explicit exit skips Rust Drop, but the OS closes only this fixture's handles.
    std::process::exit(0);
}

#[test]
fn child_exit_without_drop_releases_owned_spool() {
    let (_tmp, root) = root();
    let marker = root.join("test-owned-child");
    std::fs::write(&marker, b"fixture").unwrap();
    let status = std::process::Command::new(std::env::current_exe().unwrap())
        .args([
            "--exact",
            "record_spool::windows::tests::owned_child_fixture",
            "--nocapture",
        ])
        .env("KIRIN_H759_OWNED_CHILD_ROOT", &root)
        .status()
        .unwrap();
    assert!(status.success());
    assert_eq!(std::fs::read_dir(&root).unwrap().count(), 1);
    assert_eq!(std::fs::read(marker).unwrap(), b"child-started-before-exit");
}
