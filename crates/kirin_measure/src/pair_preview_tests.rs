use super::budget::{MAX_JSON_FILES, MAX_TOTAL_BYTES};
use super::*;
use crate::watch_snapshot_lease::WatchSnapshotLease;
use std::fs::{File, OpenOptions};
use std::io::Write;
use tempfile::TempDir;

fn scope(root: &Path) -> Scope {
    Scope {
        root: root.to_owned(),
        host: crate::current_host_process_id(),
        lifetime: 1,
        project: "project".into(),
        session: "session".into(),
        post: "post".into(),
    }
}
fn pre(root: &Path, id: &str, name: &str) -> WatchSnapshotLease {
    let path = root.join("project").join(id);
    let mut lease = WatchSnapshotLease::new();
    lease.bind(&path).unwrap();
    fs::write(
        path.join("pre.json"),
        serde_json::to_vec(&serde_json::json!({
            "instance_id":id,"name":name,"host_process_id":crate::current_host_process_id(),
            "watch_owner_id":lease.owner_id(),"signal_state":"bypassed"
        }))
        .unwrap(),
    )
    .unwrap();
    lease
}
/// What one scan concludes must not depend on the host's scheduling or I/O speed. Default clocks
/// and real deadline behaviour are covered separately.
fn scan_fixed(root: &Path) -> Snapshot {
    let now = std::time::Instant::now();
    let clock = move || now;
    let budget = Budget::with_clock(&|| false, &clock);
    scan_with(scope(root), budget)
}
fn limits(snapshot: &Snapshot) {
    let s = snapshot.stats;
    assert!(
        s.entries <= MAX_ENTRIES && s.json_files <= MAX_JSON_FILES && s.bytes <= MAX_TOTAL_BYTES
    );
    assert!(s.max_batch_entries <= 32 && s.max_batch_operations <= 8 && s.max_batch_bytes <= 65536);
    println!(
        "preview entries={} json={} bytes={} ops={} elapsed_us={} stop={:?}",
        s.entries, s.json_files, s.bytes, s.operations, s.elapsed_us, snapshot.stopped
    );
}
/// Each simulated PRE keeps its owner file open, as each real one does in its own
/// host. One test process holding 513 of them needs more than the default 256.
#[cfg(unix)]
fn allow_many_open_files() {
    let mut limit = libc::rlimit {
        rlim_cur: 0,
        rlim_max: 0,
    };
    // SAFETY: both calls only read or write this local, correctly typed value.
    unsafe {
        assert_eq!(libc::getrlimit(libc::RLIMIT_NOFILE, &mut limit), 0);
        limit.rlim_cur = limit.rlim_max.min(4096).max(limit.rlim_cur);
        assert_eq!(libc::setrlimit(libc::RLIMIT_NOFILE, &limit), 0);
    }
}
#[cfg(not(unix))]
fn allow_many_open_files() {}
#[test]
fn complete_single_and_many_never_guess_from_truncation() {
    allow_many_open_files();
    for count in [1, 31, 32, 33, 40, 100, 512, 513] {
        let temp = TempDir::new().unwrap();
        let leases: Vec<_> = (0..count)
            .map(|i| pre(temp.path(), &format!("pre-{i}"), "Same name"))
            .collect();
        let result = scan_fixed(temp.path());
        limits(&result);
        if count == 1 {
            assert_eq!(result.single_available().unwrap().id, "pre-0");
        } else {
            assert!(result.single_available().is_none());
        }
        if count <= MAX_CANDIDATES {
            assert_eq!(result.stopped, None);
            assert_eq!(result.candidates.len(), count);
        } else {
            assert!(result.stopped.is_some());
        }
        drop(leases);
    }
}
#[test]
fn dead_owner_malformed_file_and_cancel_do_not_create_a_single_candidate() {
    let temp = TempDir::new().unwrap();
    let first = pre(temp.path(), "pre-a", "");
    let second = pre(temp.path(), "pre-b", "");
    drop(second);
    assert_eq!(
        scan_fixed(temp.path()).single_available().unwrap().id,
        "pre-a"
    );
    fs::write(temp.path().join("project/pre-b/pre.json"), b"broken").unwrap();
    assert!(scan_fixed(temp.path()).single_available().is_none());
    let cancelled = scan(scope(temp.path()), &|| true);
    assert_eq!(cancelled.stopped, Some(Stop::Cancelled));
    assert_eq!(cancelled.stats.operations, 0);
    drop(first);
}
#[test]
fn canonical_claim_and_contention_are_observed_in_one_scan() {
    let temp = TempDir::new().unwrap();
    let _pre = pre(temp.path(), "pre", "PRE");
    let host = crate::current_host_process_id();
    let owner = uuid::Uuid::new_v4().to_string();
    let claim = crate::pair_claim_index::PairClaim {
        schema: crate::pair_claim_index::PAIR_CLAIM_SCHEMA.into(),
        pre_instance_id: "pre".into(),
        project_hash: "project".into(),
        post_instance_id: "other-post".into(),
        post_watch_owner_id: String::new(),
        pair_owner_id: owner.clone(),
        host_process_id: host,
        pair_claimed_at_bits: 1.0f64.to_bits(),
    };
    let proof = crate::pair_ownership_marker::engine_binding_proof_path(
        temp.path(),
        &temp.path().join("project/other-post"),
        &owner,
        host,
        "pre",
        claim.pair_claimed_at_bits,
    )
    .unwrap();
    fs::create_dir_all(proof.parent().unwrap()).unwrap();
    let proof_file = OpenOptions::new()
        .read(true)
        .write(true)
        .create_new(true)
        .open(proof)
        .unwrap();
    proof_file.lock().unwrap();
    let target = temp.path().join("pair_target").join(host.to_string());
    fs::create_dir_all(&target).unwrap();
    let lock = OpenOptions::new()
        .read(true)
        .write(true)
        .create_new(true)
        .open(target.join(".pre.lock"))
        .unwrap();
    fs::write(target.join("pre.json"), serde_json::to_vec(&claim).unwrap()).unwrap();
    let claimed = scan_fixed(temp.path());
    limits(&claimed);
    assert_eq!(claimed.stopped, None);
    assert!(claimed.single_available().is_none());
    assert_eq!(claimed.candidates[0].owner.as_deref(), Some("other-post"));
    lock.lock().unwrap();
    let contended = scan_fixed(temp.path());
    assert_eq!(contended.stopped, Some(Stop::Uncertain));
    lock.unlock().unwrap();
    drop(proof_file);
    assert_eq!(
        scan_fixed(temp.path()).single_available().unwrap().id,
        "pre"
    );
}
#[test]
fn every_visited_entry_and_json_byte_is_bounded() {
    for count in [MAX_ENTRIES - 1, MAX_ENTRIES, MAX_ENTRIES + 1] {
        let temp = TempDir::new().unwrap();
        for i in 0..count {
            File::create(temp.path().join(format!("unused-{i}"))).unwrap();
        }
        let result = scan_fixed(temp.path());
        limits(&result);
        // At the exact cap there is no room to establish EOF without guessing.
        assert_eq!(
            result.stopped,
            (count >= MAX_ENTRIES).then_some(Stop::Limit)
        );
        assert!(result.single_available().is_none());
    }
    let temp = TempDir::new().unwrap();
    let file = temp.path().join("value.json");
    // This fixture tests counts/bytes, not the host's scheduling or I/O speed.
    // Default clocks and real deadline behaviour remain covered separately.
    let fixed_now = std::time::Instant::now();
    let clock = || fixed_now;
    for size in [65536, 65537] {
        File::create(&file)
            .unwrap()
            .write_all(&vec![b' '; size])
            .unwrap();
        let mut budget = Budget::with_clock(&|| false, &clock);
        let started = std::time::Instant::now();
        let result = budget.json(&file);
        assert_eq!(
            result.is_ok(),
            size == 65536,
            "size={size} err={:?} wall_elapsed={:?} stats={:?}; fixture clock is fixed",
            result.as_ref().err(),
            started.elapsed(),
            budget.stats
        );
        assert!(budget.stats.bytes <= 65536);
    }
    let chunk = 16_384;
    fs::write(&file, vec![b' '; chunk]).unwrap();
    let mut budget = Budget::with_clock(&|| false, &clock);
    let started = std::time::Instant::now();
    for index in 0..(MAX_TOTAL_BYTES / chunk) {
        let result = budget.json(&file);
        assert!(
            result.is_ok(),
            "index={index} err={:?} wall_elapsed={:?} stats={:?}; fixture clock is fixed",
            result.as_ref().err(),
            started.elapsed(),
            budget.stats
        );
    }
    assert_eq!(budget.stats.bytes, MAX_TOTAL_BYTES);
    assert_eq!(budget.json(&file), Err(Stop::Limit));
    assert_eq!(budget.stats.json_files, MAX_TOTAL_BYTES / chunk + 1);
    fs::write(&file, b"{}").unwrap();
    let mut budget = Budget::with_clock(&|| false, &clock);
    for _ in 0..MAX_JSON_FILES {
        assert!(budget.json(&file).is_ok());
    }
    assert_eq!(budget.json(&file), Err(Stop::Limit));
    assert_eq!(budget.stats.json_files, MAX_JSON_FILES);
}
#[test]
fn slow_yields_on_a_busy_machine_do_not_consume_the_scan_deadline() {
    use std::{
        cell::Cell,
        time::{Duration, Instant},
    };
    let start = Instant::now();
    let elapsed = Cell::new(Duration::ZERO);
    let clock = || start + elapsed.get();
    // Every yield waits 5 ms for the scheduler; the long-history fixture needs about 6000 operations.
    let pause = || elapsed.set(elapsed.get() + Duration::from_millis(5));
    let mut budget = Budget::with_clock(&|| false, &clock);
    budget.pause = Some(&pause);
    for index in 0..6000 {
        assert_eq!(budget.operation(|| Ok(())), Ok(()), "operation {index}");
    }
    assert!(budget.stats.max_batch_operations <= 8);
    assert!(
        elapsed.get() <= Duration::from_millis(105),
        "{:?}",
        elapsed.get()
    );
}
#[test]
fn delayed_call_is_not_a_hard_deadline_but_prevents_further_io() {
    use std::{
        cell::Cell,
        time::{Duration, Instant},
    };
    let start = Instant::now();
    let elapsed = Cell::new(Duration::ZERO);
    let clock = || start + elapsed.get();
    let mut budget = Budget::with_clock(&|| false, &clock);
    assert_eq!(
        budget.operation(|| {
            // A single blocked syscall cannot be preempted by the scan. On
            // return, the budget must prevent the following operation.
            elapsed.set(Duration::from_millis(420));
            Ok(())
        }),
        Err(Stop::Limit)
    );
    let before = budget.stats.operations;
    assert_eq!(
        budget.operation(|| panic!("must not begin another filesystem operation")),
        Err::<(), _>(Stop::Limit)
    );
    assert_eq!(budget.stats.operations, before);
}

#[test]
fn cancelled_scope_does_not_probe_another_path_or_report_a_single() {
    use std::cell::Cell;
    let temp = TempDir::new().unwrap();
    let root = temp.path();
    let _pre = pre(root, "eligible-pre", "Eligible PRE");
    let cancelled = Cell::new(false);
    let check_cancelled = || cancelled.get();
    let mut budget = Budget::new(&check_cancelled);
    assert_eq!(
        budget.operation(|| {
            // Ownership or the POST identity may change while an operation is in flight.
            cancelled.set(true);
            Ok(())
        }),
        Err(Stop::Cancelled)
    );
    let before = budget.stats.operations;
    assert!(matches!(
        budget.json(&root.join("must-not-open")),
        Err(Stop::Cancelled)
    ));
    assert_eq!(budget.stats.operations, before);
    let snapshot = scan(scope(root), &|| cancelled.get());
    assert_eq!(snapshot.stopped, Some(Stop::Cancelled));
    assert_eq!(snapshot.stats.operations, 0);
    assert!(snapshot.single_available().is_none());
}

#[test]
fn fresh_post_single_pre_with_1947_history_and_200_stale_pre_json() {
    let temp = TempDir::new().unwrap();
    let root = temp.path();
    // One project, 200 historical instance directories, 200 valid but
    // unlocked PRE snapshots, plus 1,546 unrelated historical entries.
    let history = root.join("old-project");
    fs::create_dir(&history).unwrap();
    for i in 0..200 {
        let id = format!("old-pre-{i}");
        let instance = history.join(&id);
        fs::create_dir(&instance).unwrap();
        fs::write(
            instance.join("pre.json"),
            serde_json::to_vec(&serde_json::json!({
                "instance_id":id,"name":"Historical PRE",
                "host_process_id":crate::current_host_process_id(),
                "watch_owner_id":uuid::Uuid::new_v4().to_string(),
                "signal_state":"bypassed"
            }))
            .unwrap(),
        )
        .unwrap();
    }
    for i in 0..1546 {
        File::create(root.join(format!("historic-{i}"))).unwrap();
    }
    let _one = pre(root, "fresh-pre", "Fresh PRE");
    let first = scan_fixed(root);
    limits(&first);
    assert_eq!(first.stopped, None);
    assert!(first.stats.json_files >= 201);
    assert_eq!(first.single_available().unwrap().id, "fresh-pre");

    let _two = pre(root, "second-pre", "Second PRE");
    let second = scan_fixed(root);
    limits(&second);
    assert_eq!(second.stopped, None);
    assert!(second.stats.json_files >= 202);
    assert_eq!(second.candidates.len(), 2);
    assert!(second.single_available().is_none());
}

#[test]
fn forty_previews_offer_the_only_unowned_exact_candidate_at_ordinals_33_through_40() {
    let temp = TempDir::new().unwrap();
    let root = temp.path();
    let host = crate::current_host_process_id();
    let mut leases = Vec::new();
    let mut proofs = Vec::new();
    let target = root.join("pair_target").join(host.to_string());
    fs::create_dir_all(&target).unwrap();
    for ordinal in 1..=40 {
        let id = format!("pre-{ordinal:02}");
        let post = format!("post-{ordinal:02}");
        leases.push(pre(root, &id, "same name"));
        let owner = uuid::Uuid::new_v4().to_string();
        let claim = crate::pair_claim_index::PairClaim {
            schema: crate::pair_claim_index::PAIR_CLAIM_SCHEMA.into(),
            pre_instance_id: id.clone(),
            project_hash: "project".into(),
            post_instance_id: post.clone(),
            post_watch_owner_id: String::new(),
            pair_owner_id: owner.clone(),
            host_process_id: host,
            pair_claimed_at_bits: 1.0f64.to_bits(),
        };
        let proof = crate::pair_ownership_marker::engine_binding_proof_path(
            root,
            &root.join("project").join(post),
            &owner,
            host,
            &id,
            claim.pair_claimed_at_bits,
        )
        .unwrap();
        fs::create_dir_all(proof.parent().unwrap()).unwrap();
        let proof_file = OpenOptions::new()
            .read(true)
            .write(true)
            .create_new(true)
            .open(proof)
            .unwrap();
        proof_file.lock().unwrap();
        proofs.push(proof_file);
        File::create(target.join(format!(".{id}.lock"))).unwrap();
        fs::write(
            target.join(format!("{id}.json")),
            serde_json::to_vec(&claim).unwrap(),
        )
        .unwrap();
    }
    for ordinal in 33..=40 {
        proofs[ordinal - 1].unlock().unwrap();
        let result = scan_fixed(root);
        limits(&result);
        assert_eq!(result.stopped, None);
        assert_eq!(result.candidates.len(), 40);
        assert_eq!(
            result.single_available().unwrap().id,
            format!("pre-{ordinal:02}")
        );
        proofs[ordinal - 1].lock().unwrap();
    }
    assert!(scan_fixed(root).single_available().is_none());
    drop(leases);
    drop(proofs);
}
