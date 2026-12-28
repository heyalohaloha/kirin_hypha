//! 残りの掃除。全部この試験の一時 folder の中で行う。

use super::*;
use crate::watch_snapshot_lease::WatchSnapshotLease;
use std::sync::Barrier;

const DEAD_PID: u32 = 4242;
const HOUR: Duration = Duration::from_secs(3600);

fn root(tmp: &Path) -> PathBuf {
    let root = tmp.join(ROOT_NAME);
    fs::create_dir_all(&root).unwrap();
    root
}

fn new_id() -> String {
    Uuid::new_v4().to_string()
}

/// DAW が落ちた後の形: snapshot と、lock の外れた 2 種の印。
fn crashed_in(project: &Path, pid: u32) -> PathBuf {
    let dir = project.join(new_id());
    let owner = new_id();
    fs::create_dir_all(dir.join(WATCH_DIR)).unwrap();
    fs::create_dir_all(dir.join(PAIR_DIR)).unwrap();
    fs::write(
        dir.join("post.json"),
        format!(r#"{{"watch_owner_id":"{owner}","host_process_id":{pid}}}"#),
    )
    .unwrap();
    fs::write(dir.join(WATCH_DIR).join(format!("{owner}.lease")), b"1").unwrap();
    fs::write(dir.join(WATCH_DIR).join(format!("{owner}.vu.json")), b"{}").unwrap();
    let pair = format!("{owner}-{}.lease", "0".repeat(32));
    fs::write(dir.join(PAIR_DIR).join(pair), b"1").unwrap();
    dir
}

fn crashed(root: &Path) -> PathBuf {
    crashed_in(&root.join(new_id()), DEAD_PID)
}

fn gone(_: u32) -> ProcessState {
    ProcessState::Gone
}

fn later() -> SystemTime {
    SystemTime::now() + 25 * HOUR
}

fn sweep(root: &Path, probe: &dyn Fn(u32) -> ProcessState) -> usize {
    sweep_orphans(root, later(), probe, &|_| {})
}

fn newest(dir: &Path) -> SystemTime {
    let own = fs::metadata(dir).unwrap().modified().unwrap();
    inventory(dir)
        .unwrap()
        .iter()
        .map(|e| e.modified)
        .fold(own, Ord::max)
}

#[test]
fn a_folder_with_a_present_owner_is_kept() {
    let tmp = tempfile::tempdir().unwrap();
    let root = root(tmp.path());
    let by_pid = crashed(&root);
    // process は居ないと言われても、lock を持つ印があれば消さない。
    let by_lease = crashed(&root);
    let mut held = WatchSnapshotLease::new();
    held.bind(&by_lease).unwrap();

    let started_before = |_| ProcessState::Alive(Some(SystemTime::UNIX_EPOCH));
    assert_eq!(sweep(&root, &started_before), 0);
    assert_eq!(sweep(&root, &|_| ProcessState::Alive(None)), 0);
    assert!(by_pid.join("post.json").is_file());

    assert_eq!(sweep(&root, &gone), 1, "only the unlocked folder");
    assert!(by_lease.join("post.json").is_file());
}

#[test]
fn a_folder_whose_owner_is_gone_is_removed_with_its_empty_project() {
    let tmp = tempfile::tempdir().unwrap();
    let root = root(tmp.path());
    let dir = crashed(&root);

    assert_eq!(sweep(&root, &gone), 1);

    assert!(!dir.exists());
    assert!(!dir.parent().unwrap().exists());
    assert!(root.is_dir());
}

#[test]
fn a_reused_process_id_does_not_keep_the_folder_alive() {
    let tmp = tempfile::tempdir().unwrap();
    let root = root(tmp.path());
    let dir = crashed(&root);
    let updated = newest(&dir);

    let same = move |_| ProcessState::Alive(Some(updated - HOUR));
    assert_eq!(sweep(&root, &same), 0, "started before the last write");
    let reused = move |_| ProcessState::Alive(Some(updated + HOUR));
    assert_eq!(sweep(&root, &reused), 1, "started after the last write");
    assert!(!dir.exists());
}

#[test]
fn only_folders_untouched_for_24_hours_are_removed() {
    let tmp = tempfile::tempdir().unwrap();
    let root = root(tmp.path());
    let dir = crashed(&root);
    let updated = newest(&dir);

    let just_before = updated + ORPHAN_AGE - Duration::from_secs(1);
    assert_eq!(sweep_orphans(&root, just_before, &gone, &|_| {}), 0);
    assert_eq!(sweep_orphans(&root, updated - HOUR, &gone, &|_| {}), 0);
    assert!(dir.join("post.json").is_file());
    let just_after = updated + ORPHAN_AGE;
    assert_eq!(sweep_orphans(&root, just_after, &gone, &|_| {}), 1);
}

#[test]
fn one_sweep_removes_at_most_fifty_folders() {
    let tmp = tempfile::tempdir().unwrap();
    let root = root(tmp.path());
    let project = root.join(new_id());
    for _ in 0..SWEEP_LIMIT + 3 {
        crashed_in(&project, DEAD_PID);
    }

    assert_eq!(sweep(&root, &gone), SWEEP_LIMIT);
    assert_eq!(uuid_dirs(&project).len(), 3);
    assert_eq!(sweep(&root, &gone), 3);
    assert!(!project.exists());
}

#[cfg(unix)]
#[test]
fn symlinks_are_neither_followed_nor_removed() {
    use std::os::unix::fs::symlink;
    let tmp = tempfile::tempdir().unwrap();
    let root = root(&tmp.path().join("inside"));
    let outside_root = tmp.path().join("outside").join(ROOT_NAME);
    let outside = crashed(&outside_root);
    // 組の symlink、個体の symlink、個体の中の symlink。
    let linked_project = root.join(new_id());
    symlink(outside.parent().unwrap(), &linked_project).unwrap();
    let project = root.join(new_id());
    fs::create_dir_all(&project).unwrap();
    let linked_instance = project.join(new_id());
    symlink(&outside, &linked_instance).unwrap();
    let holder = crashed_in(&project, DEAD_PID);
    symlink(outside.join("post.json"), holder.join("meter_history.json")).unwrap();

    assert_eq!(sweep(&root, &gone), 0);
    close_instance_dir(&linked_instance, &new_id());

    assert!(outside.join("post.json").is_file());
    assert!(fs::symlink_metadata(&linked_project).is_ok());
    assert!(fs::symlink_metadata(&linked_instance).is_ok());
    assert!(holder.join("post.json").is_file(), "left as a whole");
}

#[test]
fn unknown_names_and_foreign_roots_are_left_untouched() {
    let tmp = tempfile::tempdir().unwrap();
    let root = root(tmp.path());
    let with_note = crashed(&root);
    fs::write(with_note.join("notes.txt"), b"x").unwrap();
    let with_folder = crashed(&root);
    fs::create_dir(with_folder.join("other")).unwrap();
    let odd_project = crashed_in(&root.join("analysis"), DEAD_PID);
    let odd_instance = root.join(new_id()).join("not-a-uuid");
    fs::create_dir_all(&odd_instance).unwrap();
    fs::write(odd_instance.join("post.json"), b"{}").unwrap();
    let not_ours = crashed(&tmp.path().join("someone-else"));

    assert_eq!(sweep(&root, &gone), 0);
    assert_eq!(sweep(&tmp.path().join("someone-else"), &gone), 0);

    for dir in [with_note, with_folder, odd_project, odd_instance, not_ours] {
        assert!(dir.join("post.json").is_file(), "{}", dir.display());
    }
}

#[test]
fn folders_without_enough_evidence_are_kept() {
    let tmp = tempfile::tempdir().unwrap();
    let root = root(tmp.path());
    let project = root.join(new_id());
    let legacy = project.join(new_id());
    fs::create_dir_all(&legacy).unwrap();
    fs::write(legacy.join("pre.json"), br#"{"v":2,"role":"PRE"}"#).unwrap();
    let broken = crashed_in(&project, DEAD_PID);
    fs::write(broken.join("post.json"), b"{not json").unwrap();

    assert_eq!(sweep(&root, &gone), 0);
    assert!(legacy.join("pre.json").is_file());
    assert!(broken.join("post.json").is_file());

    // 古い版でも、外れた印があれば持ち主が居ないと言える。
    fs::create_dir_all(legacy.join(WATCH_DIR)).unwrap();
    fs::write(
        legacy.join(WATCH_DIR).join(format!("{}.lease", new_id())),
        b"1",
    )
    .unwrap();
    assert_eq!(sweep(&root, &gone), 1);
    assert!(!legacy.exists());
}

#[test]
fn two_hosts_sweeping_together_remove_each_folder_once() {
    let tmp = tempfile::tempdir().unwrap();
    let root = root(tmp.path());
    let project = root.join(new_id());
    for _ in 0..40 {
        crashed_in(&project, DEAD_PID);
    }
    let start = Barrier::new(2);

    let removed: usize = std::thread::scope(|scope| {
        let hosts: Vec<_> = (0..2)
            .map(|_| {
                scope.spawn(|| {
                    start.wait();
                    sweep(&root, &gone)
                })
            })
            .collect();
        hosts.into_iter().map(|h| h.join().unwrap()).sum()
    });

    // 相手が消している途中の folder は飛ばすことがある。次の回で残りが無くなる。
    let rest = sweep(&root, &gone);
    // macOS は同じ folder への同時の rmdir を両方とも成功と返すことがある。数は少なくは出ない。
    assert!(removed + rest >= 40);
    assert!(uuid_dirs(&project).is_empty());
}

#[test]
fn an_instance_that_starts_during_removal_keeps_its_folder() {
    let tmp = tempfile::tempdir().unwrap();
    let root = root(tmp.path());
    let dir = crashed(&root);
    let lease = std::sync::Mutex::new(WatchSnapshotLease::new());

    let start = |instance: &Path| {
        let mut lease = lease.lock().unwrap();
        lease.bind(instance).unwrap();
        fs::write(
            instance.join("post.json"),
            format!(r#"{{"watch_owner_id":"{}"}}"#, lease.owner_id()),
        )
        .unwrap();
    };
    assert_eq!(sweep_orphans(&root, later(), &gone, &start), 0);

    assert!(dir.join("post.json").is_file());
    let owner = lease.lock().unwrap().owner_id().to_owned();
    assert!(crate::watch_snapshot_lease::snapshot_owner_is_live(
        &dir, &owner
    ));
}

#[cfg(unix)]
#[test]
fn a_read_only_folder_is_skipped_without_counting() {
    use std::os::unix::fs::PermissionsExt;
    let tmp = tempfile::tempdir().unwrap();
    let root = root(tmp.path());
    let dir = crashed(&root);
    fs::set_permissions(&dir, fs::Permissions::from_mode(0o500)).unwrap();

    assert_eq!(sweep(&root, &gone), 0);
    assert!(dir.join("post.json").is_file());

    fs::set_permissions(&dir, fs::Permissions::from_mode(0o700)).unwrap();
}

#[test]
fn the_startup_sweep_waits_and_runs_once() {
    let tmp = tempfile::tempdir().unwrap();
    let root = root(tmp.path());
    let own = root.join(new_id()).join(new_id());
    fs::create_dir_all(&own).unwrap();
    let done = AtomicBool::new(false);
    let mut first = None;
    let start = Instant::now();

    service_sweep_once(&done, &mut first, &own, start);
    service_sweep_once(&done, &mut first, &own, start + SWEEP_DELAY / 2);
    assert!(!done.load(Ordering::Relaxed));
    service_sweep_once(&done, &mut first, &own, start + SWEEP_DELAY);
    assert!(done.load(Ordering::Relaxed));
}

#[test]
fn the_process_probe_tells_a_running_process_from_an_exited_one() {
    match process_state(std::process::id()) {
        ProcessState::Alive(Some(started)) => assert!(started <= SystemTime::now()),
        other => assert!(
            !cfg!(any(windows, target_os = "macos")) && other == ProcessState::Alive(None),
            "{other:?}"
        ),
    }
    #[cfg(target_os = "macos")]
    {
        let mut child = std::process::Command::new("/usr/bin/true").spawn().unwrap();
        let pid = child.id();
        child.wait().unwrap();
        assert_eq!(process_state(pid), ProcessState::Gone);
    }
}

#[test]
fn the_backlog_of_519_folders_clears_fifty_at_a_time() {
    let tmp = tempfile::tempdir().unwrap();
    let root = root(tmp.path());
    let projects: Vec<PathBuf> = (0..73).map(|_| root.join(new_id())).collect();
    for i in 0..519 {
        crashed_in(&projects[i % projects.len()], DEAD_PID);
    }

    let mut rounds = 0;
    let mut removed = 0;
    let mut longest = Duration::ZERO;
    while removed < 519 {
        let begin = Instant::now();
        let step = sweep(&root, &gone);
        longest = longest.max(begin.elapsed());
        assert!(step > 0 && step <= SWEEP_LIMIT);
        removed += step;
        rounds += 1;
    }
    let held = |_| ProcessState::Alive(None);
    let begin = Instant::now();
    assert_eq!(sweep(&root, &held), 0);
    eprintln!(
        "519 folders: {rounds} sweeps, longest {longest:?}, empty rescan {:?}",
        begin.elapsed()
    );
    assert_eq!(rounds, 11);
}

/// The two SPACE files are known names: neither may keep a finished folder on disk.
fn space_residue_is_cleared(name: &str) {
    let tmp = tempfile::tempdir().unwrap();
    let root = root(tmp.path());
    let swept = crashed(&root);
    let file = swept.join(WATCH_DIR).join(format!("{}.{name}", new_id()));
    fs::write(&file, b"").unwrap();
    assert_eq!(sweep(&root, &gone), 1, "{name}");
    assert!(!swept.exists(), "{name}");

    let closed = crashed(&root);
    let owner =
        serde_json::from_slice::<serde_json::Value>(&fs::read(closed.join("post.json")).unwrap())
            .unwrap()["watch_owner_id"]
            .as_str()
            .unwrap()
            .to_owned();
    fs::write(closed.join(WATCH_DIR).join(format!("{owner}.{name}")), b"").unwrap();
    close_instance_dir(&closed, &owner);
    assert!(!closed.join(WATCH_DIR).exists(), "{name}");
}

#[test]
fn a_space_display_file_does_not_stop_the_cleanup() {
    space_residue_is_cleared("space.json");
}

#[test]
fn a_space_ask_file_left_by_kirin_os_does_not_stop_the_cleanup() {
    space_residue_is_cleared("space.ask");
}
