use super::*;
use std::fs::{self, OpenOptions};
use std::path::Path;
use std::sync::{Arc, Barrier};

fn publish_pre(root: &Path, id: &str) {
    let dir = root.join("project").join(id);
    fs::create_dir_all(&dir).unwrap();
    fs::write(
        dir.join("pre.json"),
        serde_json::to_vec(&serde_json::json!({
            "instance_id": id, "name": id, "signal_state": "inactive",
            "host_process_id": current_host_process_id(), "daw_session_id": "session"
        }))
        .unwrap(),
    )
    .unwrap();
}

#[test]
fn manual_pair_selection_during_contention_preserves_the_current_binding() {
    let fixture = tempfile::tempdir().unwrap();
    let root = fixture.path();
    let pid = current_host_process_id();
    publish_pre(root, "pre-a");
    publish_pre(root, "pre-b");
    let first = kirin_measure::PairOwnershipLease::new();
    let owner_dir = kirin_measure::pair_owner_instance_dir(root, "project", "post-a").unwrap();
    assert_eq!(
        first
            .commit_claimed_binding_if(
                root,
                Some(&owner_dir),
                Some("pre-a"),
                "project",
                "post-a",
                1.0,
                || true,
                || Some(())
            )
            .unwrap(),
        Some(())
    );
    let second = KirinHyphaEngine::new(48_000, ChannelLayout::stereo());
    *second.project_hash_cell.write().unwrap() = "project".into();
    *second.daw_session_id_cell.write().unwrap() = "session".into();
    // Use a disposable binding; no live IO or default storage path is needed.
    let (own, name) = select_live_pre_pair_choice_by_instance_for_post_project_in_session(
        root, "pre-b", "project", "session",
    )
    .unwrap();
    second
        .pair_binding
        .replace_exact(name.clone(), latch_selected_pre(name, own));
    let saved = second.paired_pre_locator().unwrap();
    let generation = second.pair_binding.generation();
    assert_eq!(saved, ("project".into(), "pre-b".into()));
    let entered = Arc::new(Barrier::new(2));
    let resume = Arc::new(Barrier::new(2));
    let (entered_on_thread, resume_on_thread) = (entered.clone(), resume.clone());
    let lock = OpenOptions::new()
        .read(true)
        .write(true)
        .open(
            root.join("pair_target")
                .join(pid.to_string())
                .join(".pre-a.lock"),
        )
        .unwrap();
    let owner = std::thread::spawn(move || {
        lock.lock().unwrap();
        entered_on_thread.wait();
        resume_on_thread.wait();
        lock.unlock().unwrap();
    });
    entered.wait();
    let auto = second.select_pair_candidate_at("pre-a", root, true);
    let changed = second.select_pair_candidate_at("pre-a", root, false);
    resume.wait();
    owner.join().unwrap();
    assert!(
        changed == PairCandidateResult::Rejected,
        "an unknown owner must not authorize a selection change"
    );
    assert_eq!(auto, PairCandidateResult::Contended);
    assert_eq!(second.paired_pre_locator().unwrap(), saved);
    assert_eq!(second.pair_binding.generation(), generation);
    assert_eq!(
        second.keep_action_notice.read().unwrap().as_deref(),
        Some("Could not confirm whether this PRE is in use. Select it again.")
    );
    assert!(
        second.select_pair_candidate_at("pre-a", root, true) == PairCandidateResult::Rejected,
        "a proven foreign owner still rejects selection"
    );
    assert_eq!(
        second.keep_action_notice.read().unwrap().as_deref(),
        Some("Could not confirm whether this PRE is in use. Select it again."),
        "automatic rejection must not overwrite a manual notice"
    );
    assert_eq!(
        second.select_pair_candidate_at("pre-a", root, false),
        PairCandidateResult::Rejected
    );
    assert_eq!(
        second.keep_action_notice.read().unwrap().as_deref(),
        Some("PRE already in use")
    );
    assert_eq!(second.paired_pre_locator().unwrap(), saved);
    let claim = kirin_measure::read_pair_claim(root, pid, "pre-a").unwrap();
    assert_eq!(claim.post_instance_id, "post-a");
    assert!(kirin_measure::pair_claim_is_owned(root, &claim));

    publish_pre(root, "pre-unreadable");
    fs::write(
        root.join("pair_target")
            .join(pid.to_string())
            .join("pre-unreadable.json"),
        b"{ incomplete claim",
    )
    .unwrap();
    assert_eq!(
        second.select_pair_candidate_at("pre-unreadable", root, false),
        PairCandidateResult::Rejected
    );
    assert_eq!(second.paired_pre_locator().unwrap(), saved);
    assert_eq!(second.pair_binding.generation(), generation);
    assert_eq!(
        second.keep_action_notice.read().unwrap().as_deref(),
        Some("Could not confirm whether this PRE is in use. Select it again.")
    );
}
