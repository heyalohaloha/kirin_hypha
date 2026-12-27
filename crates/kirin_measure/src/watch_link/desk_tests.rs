use super::*;
use std::fs;
use uuid::Uuid;

const MARK: &str = r#"{"v":1,"bus":true,"vu":true,"meter":true}"#;

struct Rig {
    root: tempfile::TempDir,
    path: PathBuf,
    owner: String,
    desk: Desk,
    start: Instant,
    open: bool,
}

impl Rig {
    fn new(mark: Option<&str>) -> Self {
        let root = tempfile::tempdir().unwrap();
        let folder = root
            .path()
            .join(Uuid::new_v4().to_string())
            .join(Uuid::new_v4().to_string());
        fs::create_dir_all(&folder).unwrap();
        let rig = Self {
            path: folder.join("post.json"),
            owner: Uuid::new_v4().to_string(),
            desk: Desk::default(),
            start: Instant::now(),
            open: false,
            root,
        };
        if let Some(mark) = mark {
            rig.mark(mark);
        }
        rig
    }

    fn mark(&self, text: &str) {
        let folder = self.root.path().join(".watch_want");
        fs::create_dir_all(&folder).unwrap();
        fs::write(folder.join("41.json"), text).unwrap();
        if let Some(seat) = self.desk.seat() {
            seat.look();
        }
    }

    /// Texts to the bus and to the file for ticks at these times.
    fn run(&mut self, post: bool, ticks: impl Iterator<Item = u64>) -> (usize, usize) {
        let (mut bus, mut file) = (0, 0);
        for ms in ticks {
            let now = self.start + Duration::from_millis(ms);
            let place = (self.path.as_path(), self.owner.as_str(), post);
            if self
                .desk
                .tick(place, "{}", (SignalState::Active, self.open), now)
            {
                bus += usize::from(self.desk.bus_due);
                self.desk
                    .send(b"{}", now, || {
                        file += 1;
                        Ok(())
                    })
                    .unwrap();
            }
        }
        (bus, file)
    }
}

fn seconds(from: u64, count: u64) -> impl Iterator<Item = u64> {
    (from * 10..(from + count) * 10).map(|n| n * 101)
}

#[test]
fn nobody_gets_five_files_a_second() {
    let mut rig = Rig::new(None);
    assert_eq!(rig.run(true, seconds(0, 10)), (0, 50));
    let mut pre = Rig::new(None);
    assert_eq!(pre.run(false, seconds(0, 10)), (0, 50));
}

/// Seats of other instances under the same root.
fn neighbours(rig: &Rig, count: usize) -> Vec<Seat> {
    (0..count)
        .map(|_| {
            let folder = rig
                .path
                .parent()
                .unwrap()
                .with_file_name(Uuid::new_v4().to_string());
            let owner = Uuid::new_v4().to_string();
            seat(&folder.join("post.json"), &owner, Role::Post).unwrap()
        })
        .collect()
}

#[test]
fn a_crowd_that_nobody_looks_at_gets_one_file_a_second_each() {
    let mut rig = Rig::new(None);
    let mut others = neighbours(&rig, FEW);
    assert_eq!(rig.run(true, seconds(0, 10)), (0, 10));
    // Playback that ends is written with the very next tick.
    let now = rig.start + Duration::from_millis(10_150);
    let place = (rig.path.as_path(), rig.owner.as_str(), true);
    let stopped = (SignalState::Inactive, false);
    assert!(rig.desk.tick(place, "{}", stopped, now));
    // Sixteen are few again, within a second.
    others.pop();
    rig.run(true, seconds(11, 1));
    assert_eq!(rig.run(true, seconds(12, 10)), (0, 50));
}

#[test]
fn a_reader_of_the_bus_gets_five_texts_and_the_file_one() {
    let mut rig = Rig::new(Some(MARK));
    assert_eq!(rig.run(true, seconds(0, 10)), (50, 10));
}

#[test]
fn a_pre_keeps_its_file_for_an_older_post_beside_a_bus() {
    let mut rig = Rig::new(Some(MARK));
    assert_eq!(rig.run(false, seconds(0, 10)), (50, 50));
    let _others = neighbours(&rig, FEW);
    rig.run(false, seconds(10, 1));
    assert_eq!(rig.run(false, seconds(11, 10)), (50, 10));
}

#[test]
fn blind_and_a_new_page_are_written_with_the_next_tick() {
    let mut rig = Rig::new(Some(MARK));
    rig.desk.shows((false, true, None));
    assert_eq!(rig.run(true, [0, 100].into_iter()), (1, 1));
    rig.desk.shows((true, true, None));
    assert_eq!(rig.run(true, [200].into_iter()), (1, 1));
    rig.desk.shows((true, true, None));
    assert_eq!(rig.run(true, [300].into_iter()), (0, 0));
}

#[test]
fn too_many_for_everything_means_two_texts_a_second() {
    let other = Uuid::new_v4();
    let focus =
        format!(r#"{{"v":1,"bus":true,"vu":true,"meter":true,"focus":{{"full":["{other}"]}}}}"#);
    let mut rig = Rig::new(Some(&focus));
    assert_eq!(rig.run(true, seconds(0, 10)), (20, 10));
    assert!(rig.desk.slim());
    // The FREQ overlays need the curve of a track whose window is open.
    rig.open = true;
    assert_eq!(rig.run(true, seconds(10, 10)), (50, 10));
    assert!(!rig.desk.slim());
}

/// Kirin OS takes "playing" from the text, so the half second must not hold a start or a stop back.
#[test]
fn a_start_and_a_stop_are_written_at_once_even_twice_a_second() {
    let other = Uuid::new_v4();
    let focus =
        format!(r#"{{"v":1,"bus":true,"vu":true,"meter":true,"focus":{{"full":["{other}"]}}}}"#);
    for post in [true, false] {
        let mut rig = Rig::new(Some(&focus));
        let written: Vec<bool> = [
            SignalState::Inactive,
            SignalState::Inactive,
            SignalState::Active,
            SignalState::Active,
            SignalState::Inactive,
            SignalState::Inactive,
        ]
        .into_iter()
        .zip(0..)
        .map(|(state, tick)| {
            let now = rig.start + Duration::from_millis(tick * 100);
            let place = (rig.path.as_path(), rig.owner.as_str(), post);
            rig.desk.tick(place, "{}", (state, false), now);
            let due = rig.desk.bus_due;
            rig.desk.send(b"{}", now, || Ok(())).unwrap();
            due
        })
        .collect();
        assert!(rig.desk.slim());
        assert_eq!(written, [true, false, true, false, true, false]);
    }
}

#[test]
fn an_edge_and_a_new_reader_are_written_at_once() {
    let mut rig = Rig::new(None);
    assert_eq!(rig.run(true, [0, 100].into_iter()), (0, 1));
    // The pulse rings 20 ms after a tick.
    assert_eq!(rig.run(true, [120].into_iter()), (0, 1));
    rig.mark(MARK);
    assert_eq!(rig.run(true, [220].into_iter()), (1, 1));
    let now = rig.start + Duration::from_millis(320);
    let place = (rig.path.as_path(), rig.owner.as_str(), true);
    assert!(rig
        .desk
        .tick(place, "{}", (SignalState::Inactive, false), now));
}

#[test]
fn without_a_place_every_tick_writes_the_file() {
    let mut rig = Rig::new(Some(MARK));
    rig.path = rig.root.path().join("project/pre-instance/pre.json");
    assert_eq!(rig.run(false, seconds(0, 2)), (0, 20));
}

#[test]
fn another_owner_starts_anew() {
    let mut rig = Rig::new(Some(MARK));
    rig.run(true, [0].into_iter());
    let before = rig.desk.seat().unwrap().path().to_owned();
    rig.owner = Uuid::new_v4().to_string();
    assert_eq!(rig.run(true, [100].into_iter()), (1, 1));
    assert!(before.exists() || rig.desk.seat().unwrap().path().exists());
}

#[test]
fn a_folder_taken_away_is_made_again_after_one_failed_write() {
    let mut rig = Rig::new(None);
    rig.run(true, [0].into_iter());
    assert!(rig.desk.settled(&rig.path));
    let now = rig.start + Duration::from_millis(200);
    let place = (rig.path.as_path(), rig.owner.as_str(), true);
    assert!(rig
        .desk
        .tick(place, "{}", (SignalState::Active, false), now));
    let gone = || Err(std::io::ErrorKind::NotFound.into());
    assert!(rig.desk.send(b"{}", now, gone).is_err());
    assert!(!rig.desk.settled(&rig.path));
}
