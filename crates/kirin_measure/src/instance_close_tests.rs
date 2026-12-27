//! 普通に閉じる個体が、自分の作った物を置き場に残さないこと（lease の公開面だけで確かめる）。

use super::WatchSnapshotLease;
use std::fs;
use std::path::{Path, PathBuf};
use uuid::Uuid;

/// 本番と同じ名前の形: `<tmp>/kirin/{組 UUID}/{個体 UUID}`。
fn instance(tmp: &Path) -> PathBuf {
    let dir = tmp
        .join("kirin")
        .join(Uuid::new_v4().to_string())
        .join(Uuid::new_v4().to_string());
    fs::create_dir_all(&dir).unwrap();
    dir
}

fn publish(dir: &Path, name: &str, owner: &str) {
    let body = format!(
        r#"{{"watch_owner_id":"{owner}","host_process_id":{}}}"#,
        std::process::id()
    );
    fs::write(dir.join(name), body).unwrap();
}

#[test]
fn closing_removes_everything_this_runtime_made_and_the_empty_folders() {
    let tmp = tempfile::tempdir().unwrap();
    let dir = instance(tmp.path());
    let mut lease = WatchSnapshotLease::new();
    lease.bind(&dir).unwrap();
    publish(&dir, "post.json", lease.owner_id());
    fs::write(dir.join("meter_history.json"), b"{}").unwrap();
    let completed = dir.join("local_blind").join("completed");
    fs::create_dir_all(&completed).unwrap();
    fs::write(completed.join("request-1.pcm"), b"pcm").unwrap();

    drop(lease);

    assert!(!dir.exists(), "the closed runtime left its folder behind");
    assert!(!dir.parent().unwrap().exists(), "empty project folder");
    assert!(tmp.path().join("kirin").is_dir(), "the root itself stays");
}

#[test]
fn closing_keeps_the_folder_a_replacement_runtime_already_holds() {
    let tmp = tempfile::tempdir().unwrap();
    let dir = instance(tmp.path());
    let mut old = WatchSnapshotLease::new();
    old.bind(&dir).unwrap();
    let mut new = WatchSnapshotLease::new();
    new.bind(&dir).unwrap();
    publish(&dir, "pre.json", new.owner_id());
    fs::write(dir.join("meter_history.json"), b"{}").unwrap();

    drop(old);

    assert!(dir.join("pre.json").is_file());
    assert!(dir.join("meter_history.json").is_file());
    drop(new);
    assert!(!dir.exists());
}

#[test]
fn closing_never_removes_a_snapshot_that_names_another_owner() {
    let tmp = tempfile::tempdir().unwrap();
    let dir = instance(tmp.path());
    let mut lease = WatchSnapshotLease::new();
    lease.bind(&dir).unwrap();
    // 古い版の形（owner を書かない）。
    fs::write(dir.join("pre.json"), br#"{"v":2,"role":"PRE"}"#).unwrap();
    fs::write(dir.join("meter_history.json"), b"{}").unwrap();

    drop(lease);

    assert!(dir.join("pre.json").is_file());
    assert!(dir.join("meter_history.json").is_file());
}

#[test]
fn moving_to_a_restored_instance_id_cleans_the_folder_left_behind() {
    let tmp = tempfile::tempdir().unwrap();
    let first = instance(tmp.path());
    let restored = instance(tmp.path());
    let mut lease = WatchSnapshotLease::new();
    lease.bind(&first).unwrap();
    publish(&first, "pre.json", lease.owner_id());

    lease.bind(&restored).unwrap();

    assert!(!first.exists(), "the pre-restore folder was left behind");
    assert!(restored.is_dir());
}

#[test]
fn releasing_the_engine_pair_marker_removes_the_emptied_folder() {
    let tmp = tempfile::tempdir().unwrap();
    let dir = instance(tmp.path());
    let mut watch = WatchSnapshotLease::new();
    watch.bind(&dir).unwrap();
    publish(&dir, "post.json", watch.owner_id());
    let pair = crate::pair_ownership_lease::PairOwnershipLease::new();
    pair.bind(&dir, Some("pre-a"), 1.0).unwrap();

    // IO thread が先に降り、engine の pair の印は後で外れる。
    drop(watch);
    assert!(
        dir.join(".pair_owners").is_dir(),
        "the engine still holds its marker"
    );
    assert!(!dir.join("post.json").exists());
    drop(pair);

    assert!(!dir.exists());
}

/// Windows は外した pair の印の file が残る。その形を作り、自分の分だけが消えることを確かめる。
#[test]
fn releasing_removes_only_this_engines_retired_pair_markers() {
    let tmp = tempfile::tempdir().unwrap();
    let marker = |dir: &Path, owner: &str| {
        let name = format!("{owner}-{}.lease", "0".repeat(32));
        dir.join(".pair_owners").join(name)
    };
    for foreign_owner in [None, Some(Uuid::new_v4().to_string())] {
        let dir = instance(tmp.path());
        let pair = crate::pair_ownership_lease::PairOwnershipLease::new();
        pair.bind(&dir, Some("pre-a"), 1.0).unwrap();
        let retired = marker(&dir, pair.owner_id());
        fs::write(&retired, b"1").unwrap();
        let foreign = foreign_owner.map(|owner| marker(&dir, &owner));
        if let Some(path) = &foreign {
            fs::write(path, b"1").unwrap();
        }

        drop(pair);

        assert!(!retired.exists(), "this engine's retired marker stayed");
        match foreign {
            Some(path) => assert!(path.is_file(), "another owner's marker was removed"),
            None => assert!(!dir.exists(), "the folder stayed"),
        }
    }
}
