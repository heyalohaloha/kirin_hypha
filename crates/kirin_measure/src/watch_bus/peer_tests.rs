use super::*;
use std::fs;

struct Home {
    root: tempfile::TempDir,
    file: PathBuf,
}

fn home() -> Home {
    let root = tempfile::tempdir().unwrap();
    let folder = root
        .path()
        .join(Uuid::new_v4().to_string())
        .join(Uuid::new_v4().to_string());
    fs::create_dir_all(&folder).unwrap();
    Home {
        file: folder.join("pre.json"),
        root,
    }
}

/// Look at the folder and the slots now instead of at the next period.
fn forget(root: &Path) {
    hold(shelves()).remove(root);
}

fn shelf_files(root: &Path) -> usize {
    fs::read_dir(root.join(DIRECTORY)).map_or(0, |entries| entries.count())
}

#[test]
fn the_newest_body_arrives_and_leaves_with_its_owner() {
    let home = home();
    let mut slot = Slot::default();
    assert_eq!(read(&home.file, Kind::Snapshot), None);
    assert!(slot.put(&home.file, Kind::Snapshot, b"{\"n\":1}"));
    forget(home.root.path());
    assert_eq!(read(&home.file, Kind::Snapshot).unwrap(), b"{\"n\":1}");
    for n in 2..200 {
        let body = format!("{{\"n\":{n},\"pad\":\"{}\"}}", "x".repeat(n * 7 % 900));
        assert!(slot.put(&home.file, Kind::Snapshot, body.as_bytes()));
        assert_eq!(read(&home.file, Kind::Snapshot).unwrap(), body.as_bytes());
    }
    assert_eq!(read(&home.file, Kind::History), None);
    drop(slot);
    assert_eq!(read(&home.file, Kind::Snapshot), None);
    assert_eq!(
        shelf_files(home.root.path()),
        0,
        "the last owner takes the file"
    );
}

#[test]
fn a_body_that_does_not_fit_is_not_answered_with_the_one_before() {
    let home = home();
    let mut slot = Slot::default();
    assert!(slot.put(&home.file, Kind::History, &[7; MAX_BODY]));
    forget(home.root.path());
    assert_eq!(read(&home.file, Kind::History).unwrap().len(), MAX_BODY);
    assert!(!slot.put(&home.file, Kind::History, &[7; MAX_BODY + 1]));
    assert_eq!(read(&home.file, Kind::History), None);
    assert!(slot.put(&home.file, Kind::History, b"{}"));
    assert_eq!(read(&home.file, Kind::History).unwrap(), b"{}");
}

#[test]
fn a_reused_slot_never_answers_for_its_former_owner() {
    let [first, second] = {
        let a = home();
        let folder = a
            .root
            .path()
            .join(Uuid::new_v4().to_string())
            .join(Uuid::new_v4().to_string());
        let b = folder.join("pre.json");
        [(Some(a.root), a.file), (None, b)]
    };
    let root = first.0.as_ref().unwrap().path();
    let mut keeper = Slot::default();
    let mut old = Slot::default();
    assert!(keeper.put(&first.1, Kind::History, b"[]"));
    assert!(old.put(&first.1, Kind::Snapshot, b"old"));
    forget(root);
    assert_eq!(read(&first.1, Kind::Snapshot).unwrap(), b"old");
    drop(old);
    let mut new = Slot::default();
    assert!(new.put(&second.1, Kind::Snapshot, b"new"));
    assert_eq!(read(&first.1, Kind::Snapshot), None);
    forget(root);
    assert_eq!(read(&second.1, Kind::Snapshot).unwrap(), b"new");
}

#[test]
fn an_abandoned_file_and_a_double_identity_leave_the_answer_to_the_ordinary_file() {
    let home = home();
    let mut slot = Slot::default();
    assert!(slot.put(&home.file, Kind::Snapshot, b"mine"));
    let folder = home.root.path().join(DIRECTORY);
    let own = fs::read_dir(&folder)
        .unwrap()
        .next()
        .unwrap()
        .unwrap()
        .path();
    let twin = folder.join(format!("7-{}.{SUFFIX}", Uuid::new_v4().simple()));
    fs::copy(&own, &twin).unwrap();
    forget(home.root.path());
    assert_eq!(read(&home.file, Kind::Snapshot), None);
    // Nobody holds the copy open: the next file of any process removes it.
    let other = Store::create(home.root.path(), SUFFIX, 64).unwrap();
    assert!(!twin.exists());
    assert!(own.exists(), "a file in use stays");
    forget(home.root.path());
    assert_eq!(read(&home.file, Kind::Snapshot).unwrap(), b"mine");
    drop(other);
}

#[test]
fn a_reader_beside_a_busy_writer_sees_whole_bodies_only() {
    let home = home();
    let mut slot = Slot::default();
    let body = |n: usize| vec![b'a' + (n % 26) as u8; 200 + n * 997 % 30_000];
    assert!(slot.put(&home.file, Kind::History, &body(0)));
    forget(home.root.path());
    let done = std::sync::atomic::AtomicBool::new(false);
    let file = &home.file;
    std::thread::scope(|scope| {
        let reader = scope.spawn(|| {
            let mut whole = 0;
            while !done.load(std::sync::atomic::Ordering::SeqCst) {
                if let Some(got) = read(file, Kind::History) {
                    assert!(got.iter().all(|b| *b == got[0]), "a torn body");
                    whole += 1;
                }
            }
            whole
        });
        for n in 1..3000 {
            assert!(slot.put(file, Kind::History, &body(n)));
        }
        done.store(true, std::sync::atomic::Ordering::SeqCst);
        assert!(reader.join().unwrap() > 0);
    });
    assert_eq!(read(&home.file, Kind::History).unwrap(), body(2999));
}

#[test]
fn a_folder_without_identities_keeps_its_file() {
    let root = tempfile::tempdir().unwrap();
    let file = root
        .path()
        .join("project")
        .join("pre-instance")
        .join("pre.json");
    let mut relay = Relay::default();
    let now = Instant::now();
    assert_eq!(
        relay.send(&file, Kind::History, b"{}".to_vec(), now),
        Err(b"{}".to_vec())
    );
    assert_eq!(read(&file, Kind::History), None);
    assert_eq!(shelf_files(root.path()), 0);
}

#[test]
fn the_file_follows_once_a_second_and_after_the_last_change() {
    let home = home();
    let mut relay = Relay::default();
    let start = Instant::now();
    let at = |ms| start + Duration::from_millis(ms);
    for (ms, body, filed) in [
        (0, "1", "1"),
        (100, "2", "1"),
        (900, "3", "1"),
        (1000, "4", "4"),
        (1100, "5", "4"),
    ] {
        relay
            .send(&home.file, Kind::History, body.into(), at(ms))
            .unwrap();
        assert_eq!(fs::read_to_string(&home.file).unwrap(), filed, "{ms}");
    }
    relay.settle(at(1900));
    assert_eq!(fs::read_to_string(&home.file).unwrap(), "4");
    relay.settle(at(2000));
    assert_eq!(fs::read_to_string(&home.file).unwrap(), "5");
}
