use super::*;

fn isolated_dir(label: &str) -> PathBuf {
    let dir = std::env::temp_dir().join(format!(
        "kirin_watch_lease_{label}_{}_{}",
        std::process::id(),
        Uuid::new_v4()
    ));
    fs::create_dir_all(&dir).unwrap();
    dir
}

fn write_owned_snapshot(instance_dir: &Path, owner_id: &str) -> PathBuf {
    let snapshot = instance_dir.join("post.json");
    fs::write(&snapshot, format!(r#"{{"watch_owner_id":"{owner_id}"}}"#)).unwrap();
    snapshot
}

/// The age is set on the file, so no test waits for the clock to move.
fn written_a_second_ago(path: &std::path::Path) {
    let past = std::time::SystemTime::now() - Duration::from_secs(1);
    let file = fs::File::options().write(true).open(path).unwrap();
    file.set_modified(past).unwrap();
}

#[test]
fn live_runtime_is_visible_and_drop_releases_immediately() {
    let instance_dir = isolated_dir("drop");
    let mut lease = WatchSnapshotLease::new();
    lease.bind(&instance_dir).unwrap();
    let snapshot = write_owned_snapshot(&instance_dir, lease.owner_id());
    assert!(snapshot_file_has_live_owner(&snapshot));

    drop(lease);
    assert!(!snapshot_file_has_live_owner(&snapshot));
    let _ = fs::remove_dir_all(instance_dir);
}

#[test]
fn old_teardown_cannot_release_recreated_runtime_in_same_directory() {
    let instance_dir = isolated_dir("recreate");
    let mut old = WatchSnapshotLease::new();
    old.bind(&instance_dir).unwrap();
    let mut new = WatchSnapshotLease::new();
    new.bind(&instance_dir).unwrap();
    let snapshot = write_owned_snapshot(&instance_dir, new.owner_id());

    drop(old);
    assert!(snapshot_file_has_live_owner(&snapshot));
    drop(new);
    assert!(!snapshot_file_has_live_owner(&snapshot));
    let _ = fs::remove_dir_all(instance_dir);
}

#[test]
fn legacy_snapshot_without_owner_keeps_mtime_compatibility() {
    let instance_dir = isolated_dir("legacy");
    let snapshot = instance_dir.join("pre.json");
    fs::write(&snapshot, br#"{"v":2,"role":"PRE"}"#).unwrap();
    assert!(snapshot_file_has_live_owner(&snapshot));
    let _ = fs::remove_dir_all(instance_dir);
}

#[test]
fn invalid_owner_cannot_escape_instance_directory() {
    let instance_dir = isolated_dir("invalid");
    assert!(!snapshot_owner_is_live(&instance_dir, "../foreign"));
    let _ = fs::remove_dir_all(instance_dir);
}

#[test]
fn unlocked_crash_orphan_is_not_live_even_while_marker_remains() {
    let instance_dir = isolated_dir("crash_orphan");
    let owner_id = Uuid::new_v4().to_string();
    let marker = owner_marker_path(&instance_dir, &owner_id).unwrap();
    fs::create_dir_all(marker.parent().unwrap()).unwrap();
    fs::write(&marker, b"1").unwrap();

    assert!(marker.is_file(), "fixture must retain the crash residue");
    assert!(!snapshot_owner_is_live(&instance_dir, &owner_id));
    assert_eq!(sweep_released_owner_markers(&instance_dir), 1);
    assert!(!marker.exists());
    let _ = fs::remove_dir_all(instance_dir);
}

#[test]
fn startup_marker_sweep_preserves_locked_live_owner() {
    let instance_dir = isolated_dir("live_sweep");
    let mut lease = WatchSnapshotLease::new();
    lease.bind(&instance_dir).unwrap();

    assert_eq!(sweep_released_owner_markers(&instance_dir), 0);
    assert!(snapshot_owner_is_live(&instance_dir, lease.owner_id()));
    drop(lease);
    let _ = fs::remove_dir_all(instance_dir);
}

#[test]
fn rebinding_after_external_unlink_does_not_delete_recreated_marker() {
    let instance_dir = isolated_dir("external_unlink");
    let mut lease = WatchSnapshotLease::new();
    lease.bind(&instance_dir).unwrap();
    let marker = owner_marker_path(&instance_dir, lease.owner_id()).unwrap();
    fs::remove_file(&marker).unwrap();

    lease.bind(&instance_dir).unwrap();

    assert!(marker.is_file());
    assert!(snapshot_owner_is_live(&instance_dir, lease.owner_id()));
    drop(lease);
    assert!(!marker.exists());
    let _ = fs::remove_dir_all(instance_dir);
}

#[test]
fn live_owner_keeps_stale_snapshot_selectable_but_legacy_does_not() {
    let instance_dir = isolated_dir("pair_choice");
    let mut lease = WatchSnapshotLease::new();
    lease.bind(&instance_dir).unwrap();
    let owned = write_owned_snapshot(&instance_dir, lease.owner_id());
    assert!(snapshot_file_is_live_pair_choice(&owned, Duration::ZERO));

    let legacy = instance_dir.join("pre.json");
    fs::write(&legacy, br#"{"v":2,"role":"PRE"}"#).unwrap();
    written_a_second_ago(&legacy);
    assert!(!snapshot_file_is_live_pair_choice(&legacy, Duration::ZERO));
    let _ = fs::remove_dir_all(instance_dir);
}

#[test]
fn paired_evidence_requires_a_recent_write_even_with_a_live_owner() {
    let instance_dir = isolated_dir("pair_evidence");
    let mut lease = WatchSnapshotLease::new();
    lease.bind(&instance_dir).unwrap();
    let snapshot = write_owned_snapshot(&instance_dir, lease.owner_id());
    assert!(snapshot_file_is_fresh_runtime_evidence(
        &snapshot,
        Duration::from_secs(1)
    ));
    written_a_second_ago(&snapshot);
    assert!(!snapshot_file_is_fresh_runtime_evidence(
        &snapshot,
        Duration::ZERO
    ));
    let _ = fs::remove_dir_all(instance_dir);
}

#[test]
fn legacy_snapshot_is_not_current_runtime_evidence() {
    let instance_dir = isolated_dir("legacy_evidence");
    let snapshot = instance_dir.join("pre.json");
    fs::write(&snapshot, br#"{"v":2,"role":"PRE"}"#).unwrap();

    assert!(snapshot_file_has_live_owner(&snapshot));
    assert!(!snapshot_file_has_current_live_owner(&snapshot));
    assert!(!snapshot_file_is_fresh_runtime_evidence(
        &snapshot,
        Duration::from_secs(1)
    ));
    let _ = fs::remove_dir_all(instance_dir);
}

#[test]
fn removed_marker_is_recreated_on_the_very_next_bind() {
    let instance_dir = isolated_dir("removed-marker");
    let mut lease = WatchSnapshotLease::new();
    lease.bind(&instance_dir).unwrap();
    let marker = owner_marker_path(&instance_dir, lease.owner_id()).unwrap();
    let snapshot = write_owned_snapshot(&instance_dir, lease.owner_id());
    // 直前に path を見たばかりでも、消された事は次の bind で分かる。
    lease.bind(&instance_dir).unwrap();
    fs::remove_file(&marker).unwrap();
    assert!(!snapshot_file_has_live_owner(&snapshot));
    lease.bind(&instance_dir).unwrap();
    assert!(marker.is_file());
    assert!(snapshot_file_has_live_owner(&snapshot));
    drop(lease);
    let _ = fs::remove_dir_all(instance_dir);
}

#[test]
fn renamed_marker_is_recreated_within_the_path_look_period() {
    let instance_dir = isolated_dir("renamed-marker");
    let mut lease = WatchSnapshotLease::new();
    lease.bind(&instance_dir).unwrap();
    let marker = owner_marker_path(&instance_dir, lease.owner_id()).unwrap();
    fs::rename(&marker, marker.with_extension("moved")).unwrap();
    std::thread::sleep(PATH_LOOK_PERIOD + Duration::from_millis(50));
    lease.bind(&instance_dir).unwrap();
    assert!(marker.is_file());
    drop(lease);
    let _ = fs::remove_dir_all(instance_dir);
}
