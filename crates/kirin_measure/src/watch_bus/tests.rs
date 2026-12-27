use super::layout::*;
use super::*;
use std::{
    fs,
    path::PathBuf,
    sync::{
        atomic::{AtomicU32, Ordering::SeqCst},
        Arc, Mutex,
    },
    time::{Duration, Instant, SystemTime},
};

const MARK: &str = r#"{"v":1,"bus":true,"vu":true,"meter":true}"#;

struct Row {
    entry: Entry,
    needle: Option<Vec<u8>>,
    text: Option<Vec<u8>>,
}

/// The whole file in one read, as Kirin OS takes it.
fn rows(path: &Path) -> Vec<Row> {
    let file = fs::read(path).unwrap();
    if file[..4] == [0; 4] {
        return Vec::new(); // Its owner has not written the head yet.
    }
    assert_eq!(file[..4], WATCH.magic);
    assert_eq!(file.len(), WATCH.bytes());
    let at = |at| get_u32(&file, at).unwrap() as usize;
    assert_eq!([at(4), at(8), at(12), at(16)], [1, 256, 64, 64]);
    assert_eq!(
        [at(20), at(24), at(28), at(32)],
        [1024, 16_448, 16_640, 278_592]
    );
    assert_eq!(at(56) as u32, std::process::id());
    let (small, large) = (at(24), at(32));
    (0..at(36))
        .map(|slot| {
            let entry = Entry::get(&file[entry_at(slot)..]).unwrap();
            let body = |at: usize, size: usize, number| {
                get_frame(&file[at..at + size], number, entry.generation).map(<[u8]>::to_vec)
            };
            Row {
                entry,
                needle: body(small + slot * WATCH.small, WATCH.small, entry.small),
                text: body(large + slot * WATCH.large, WATCH.large, entry.large),
            }
        })
        .collect()
}

fn until(what: &str, mut done: impl FnMut() -> bool) {
    let end = Instant::now() + Duration::from_secs(20);
    while !done() {
        assert!(Instant::now() < end, "{what}");
        std::thread::sleep(Duration::from_millis(60));
    }
}

fn place(root: &Path, group: Uuid) -> PathBuf {
    root.join(group.to_string())
        .join(Uuid::new_v4().to_string())
        .join("post.json")
}

fn mark(root: &Path, text: &str) {
    let folder = root.join(".watch_want");
    fs::create_dir_all(&folder).unwrap();
    fs::write(folder.join("41.json"), text).unwrap();
}

/// Counts up, and closes when told to.
#[derive(Default)]
struct Count(AtomicU32, Mutex<bool>);

impl NeedleSource for Count {
    fn needle(&self, _: Instant, _: SystemTime) -> Needle {
        if *self.1.lock().unwrap() {
            return Needle::Closed;
        }
        let n = self.0.fetch_add(1, SeqCst);
        Needle::Value(format!("{{\"n\":{n}}}").into_bytes())
    }
}

#[test]
fn every_instance_has_one_place_and_the_last_one_takes_the_file() {
    let root = tempfile::tempdir().unwrap();
    let group = Uuid::new_v4();
    mark(root.path(), MARK);
    let owners: Vec<_> = (0..128).map(|_| Uuid::new_v4()).collect();
    let mut seats: Vec<_> = owners
        .iter()
        .map(|owner| {
            let file = place(root.path(), group);
            seat(&file, &owner.to_string(), Role::Post).unwrap()
        })
        .collect();
    let path = seats[0].path().to_owned();
    assert_eq!(fs::read_dir(path.parent().unwrap()).unwrap().count(), 1);
    for (n, seat) in seats.iter().enumerate() {
        assert_eq!(seat.demand().snapshot(), Some(Detail::Full));
        assert!(seat.snapshot(format!("{{\"n\":{n}}}").as_bytes()));
    }
    until("all snapshots", || {
        rows(&path).iter().filter(|r| r.text.is_some()).count() == 128
    });
    for (n, row) in rows(&path).iter().enumerate() {
        assert_eq!(row.entry.owner, *owners[n].as_bytes());
        assert_eq!(row.entry.group, *group.as_bytes());
        assert_eq!((row.entry.used, row.entry.role), (true, 2));
        assert_eq!(
            row.text.as_deref(),
            Some(format!("{{\"n\":{n}}}").as_bytes())
        );
        assert_eq!(row.entry.small, 0, "no needle was ever given");
    }
    // One that is too long keeps the caller's file and never replaces the last good text.
    assert!(!seats[3].snapshot(&vec![b' '; WATCH.large]));
    // A left place is empty, then belongs to somebody else with another generation.
    let left = rows(&path)[5].entry.generation;
    drop(seats.remove(5));
    until("left", || !rows(&path)[5].entry.used);
    let owner = Uuid::new_v4();
    let file = place(root.path(), group);
    seats.push(seat(&file, &owner.to_string(), Role::Pre).unwrap());
    until("taken", || rows(&path)[5].entry.used);
    let row = &rows(&path)[5];
    assert_eq!((row.entry.role, row.entry.owner), (1, *owner.as_bytes()));
    assert_ne!(row.entry.generation, left);
    assert!(row.text.is_none() && row.entry.large == 0);
    seats.clear();
    assert!(!path.exists());
}

#[test]
fn needles_flow_only_while_somebody_looks_and_are_withdrawn_once() {
    let root = tempfile::tempdir().unwrap();
    let group = Uuid::new_v4();
    let owner = Uuid::new_v4();
    let seat = seat(&place(root.path(), group), &owner.to_string(), Role::Post).unwrap();
    let count = Arc::new(Count::default());
    let source: Arc<dyn NeedleSource> = count.clone();
    seat.needles_from(&source);
    let path = seat.path().to_owned();
    until("the head", || !rows(&path).is_empty());
    let needle = || rows(&path).pop().unwrap();
    std::thread::sleep(Duration::from_millis(300));
    assert_eq!(count.0.load(SeqCst), 0, "nobody asked");
    assert_eq!(seat.demand().needle(), NeedleRoute::Quiet);

    mark(root.path(), MARK);
    until("needles", || needle().needle.is_some_and(|n| n.len() > 5));
    assert_eq!(seat.demand().needle(), NeedleRoute::Bus);
    *count.1.lock().unwrap() = true;
    until("withdrawn", || {
        needle().needle.is_some_and(|n| n.is_empty())
    });
    let number = needle().entry.small;
    std::thread::sleep(Duration::from_millis(200));
    assert_eq!(needle().entry.small, number, "said once");
    *count.1.lock().unwrap() = false;
    until("again", || needle().entry.small > number + 3);

    // A list of needles without this one closes it, although the reader is still there.
    let other = Uuid::new_v4();
    let focus =
        format!(r#"{{"v":1,"bus":true,"vu":true,"meter":true,"focus":{{"needles":["{other}"]}}}}"#);
    mark(root.path(), &focus);
    until("not on screen", || {
        needle().needle.is_some_and(|n| n.is_empty())
    });
    assert_eq!(seat.demand().snapshot(), Some(Detail::Slim));

    mark(root.path(), MARK);
    assert!(seat.snapshot(b"{}"));
    until("a text", || needle().text.is_some());
    fs::remove_file(root.path().join(".watch_want/41.json")).unwrap();
    until("nobody", || needle().entry.large == 0);
    assert_eq!(seat.demand().needle(), NeedleRoute::Quiet);
    assert!(seat.snapshot(b"{}"));
    until("a later number", || needle().entry.large == 2);
}

#[test]
fn an_older_reader_gets_its_files_and_a_plain_folder_has_no_place() {
    let root = tempfile::tempdir().unwrap();
    let owner = Uuid::new_v4().to_string();
    mark(root.path(), r#"{"v":1,"vu":true}"#);
    let file = place(root.path(), Uuid::new_v4());
    let seat = seat(&file, &owner, Role::Post).unwrap();
    assert_eq!(seat.demand().needle(), NeedleRoute::File);
    assert_eq!(seat.demand().snapshot(), None);
    let plain = root.path().join("project/post-instance/post.json");
    assert!(super::seat(&plain, &owner, Role::Post).is_none());
}
