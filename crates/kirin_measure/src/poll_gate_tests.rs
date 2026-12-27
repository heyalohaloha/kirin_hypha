use super::*;

const TICK: Duration = Duration::from_millis(100);

fn gate() -> Gate {
    Gate::new(SHARE, RECHECK, SETTLE)
}

/// 25 組の PRE が、それぞれの受け口（同じ folder の別の名）を 100 ms ごとに 10 秒見る。
#[test]
fn absent_inboxes_are_answered_from_one_folder_stamp() {
    let root = tempfile::tempdir().unwrap();
    let paths: Vec<_> = (0..25)
        .map(|i| root.path().join(format!("{i}.json")))
        .collect();
    let mut gate = gate();
    let start = Instant::now();
    let wall = SystemTime::now() + Duration::from_secs(5);
    for tick in 0..100u32 {
        for (i, path) in paths.iter().enumerate() {
            let now = start + TICK * tick + Duration::from_millis(4 * i as u64);
            assert!(gate.read(path, now, wall).is_none());
        }
    }
    // 直に読む形は 2,500 回。folder は 1 秒に 34 回まで、各 file は 2 秒に 1 回。
    assert!(gate.touches <= 340 + 25 * 6, "touches {}", gate.touches);
}

/// file system の時刻が、見た folder の時刻を過ぎるまで書く（刻みの粗い所でも、次の変わりが別の時刻になる）。
fn until_the_clock_leaves(folder: &Path) {
    let seen = fs::metadata(folder).unwrap().modified().unwrap();
    let probe = tempfile::NamedTempFile::new_in(std::env::temp_dir()).unwrap();
    let give_up = Instant::now() + Duration::from_secs(5);
    while fs::metadata(probe.path()).unwrap().modified().unwrap() <= seen {
        assert!(Instant::now() < give_up, "the clock did not move");
        fs::write(probe.path(), b"tick").unwrap();
        std::thread::yield_now();
    }
}

#[test]
fn a_signal_is_seen_on_the_next_tick_and_so_are_its_change_and_removal() {
    let root = tempfile::tempdir().unwrap();
    let path = root.path().join("a.json");
    let other = root.path().join("a.tmp");
    let mut gate = gate();
    let start = Instant::now();
    let later = |ms: u64| start + Duration::from_millis(ms);
    let wall = SystemTime::now() + Duration::from_secs(5);
    assert!(gate.read(&path, start, wall).is_none());
    until_the_clock_leaves(root.path());
    fs::write(&other, b"one").unwrap();
    fs::rename(&other, &path).unwrap();
    assert_eq!(&*gate.read(&path, later(100), wall).unwrap(), b"one");
    until_the_clock_leaves(root.path());
    fs::write(&other, b"two!").unwrap();
    fs::rename(&other, &path).unwrap();
    assert_eq!(&*gate.read(&path, later(200), wall).unwrap(), b"two!");
    until_the_clock_leaves(root.path());
    fs::remove_file(&path).unwrap();
    assert!(gate.read(&path, later(300), wall).is_none());
}

#[test]
fn a_folder_that_does_not_exist_yet_is_not_an_error() {
    let root = tempfile::tempdir().unwrap();
    let path = root.path().join("later/a.json");
    let mut gate = gate();
    let start = Instant::now();
    let wall = SystemTime::now() + Duration::from_secs(5);
    assert!(gate.read(&path, start, wall).is_none());
    fs::create_dir(path.parent().unwrap()).unwrap();
    fs::write(&path, b"x").unwrap();
    assert_eq!(&*gate.read(&path, start + TICK, wall).unwrap(), b"x");
}

#[cfg(unix)]
#[test]
fn a_file_that_could_not_be_read_once_is_not_remembered_as_missing() {
    use std::os::unix::fs::PermissionsExt;
    let root = tempfile::tempdir().unwrap();
    let path = root.path().join("a.json");
    fs::write(&path, b"stop").unwrap();
    fs::set_permissions(&path, fs::Permissions::from_mode(0o000)).unwrap();
    let mut gate = gate();
    let start = Instant::now();
    let wall = SystemTime::now() + Duration::from_secs(5);
    assert!(gate.read(&path, start, wall).is_none());
    // folder は動かない（権利だけが戻る）。無いと覚えていれば 2 秒 None のまま。
    fs::set_permissions(&path, fs::Permissions::from_mode(0o600)).unwrap();
    assert_eq!(&*gate.read(&path, start + TICK, wall).unwrap(), b"stop");
}
