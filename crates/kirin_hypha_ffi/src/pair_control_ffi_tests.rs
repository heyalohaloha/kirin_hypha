use super::*;
use kirin_measure::select_live_pre_pair_choice_by_instance_for_post_project_in_session;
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
    let mut fenced = 0;
    let auto = second.select_pair_candidate_at_with_hook("pre-a", root, true, || fenced += 1);
    let changed = second.select_pair_candidate_at_with_hook("pre-a", root, false, || fenced += 1);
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
        second.pair_action_notice.read().unwrap().as_deref(),
        Some("Could not confirm whether this PRE is in use. Select it again.")
    );
    assert!(
        second.select_pair_candidate_at("pre-a", root, true) == PairCandidateResult::Rejected,
        "a proven foreign owner still rejects selection"
    );
    assert_eq!(
        second.pair_action_notice.read().unwrap().as_deref(),
        Some("Could not confirm whether this PRE is in use. Select it again."),
        "automatic rejection must not overwrite a manual notice"
    );
    assert_eq!(
        second.select_pair_candidate_at("pre-a", root, false),
        PairCandidateResult::Rejected
    );
    assert_eq!(
        second.pair_action_notice.read().unwrap().as_deref(),
        Some("PRE already in use")
    );
    assert_eq!(second.paired_pre_locator().unwrap(), saved);
    let claim = kirin_measure::read_pair_claim(root, pid, "pre-a").unwrap();
    assert_eq!(claim.post_instance_id, "post-a");
    assert!(kirin_measure::pair_claim_is_owned(root, &claim));

    assert_eq!(
        second.select_pair_candidate_at_with_hook("missing-pre", root, false, || fenced += 1),
        PairCandidateResult::Rejected
    );
    assert_eq!(
        second.select_pair_candidate_at_with_hook("pre-b", root, false, || fenced += 1),
        PairCandidateResult::Selected
    );
    assert_eq!(
        fenced, 0,
        "failure, contention and same pair never fence old audio"
    );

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
        second.pair_action_notice.read().unwrap().as_deref(),
        Some("Could not confirm whether this PRE is in use. Select it again.")
    );
    publish_pre(root, "pre-c");
    let replaced = second.select_pair_candidate_at_with_hook("pre-c", root, false, || {
        fenced += 1;
        assert_eq!(
            second.pair_binding.generation(),
            generation,
            "fence belongs before generation publication"
        );
    });
    assert_eq!(replaced, PairCandidateResult::Selected);
    assert_eq!(fenced, 1);
    assert_eq!(
        second.paired_pre_locator().unwrap(),
        ("project".into(), "pre-c".into())
    );
}

#[test]
fn ambiguous_manual_selection_reports_existing_reason_without_replacing_pair() {
    let fixture = tempfile::tempdir().unwrap();
    let root = fixture.path();
    publish_pre(root, "pre-current");
    for project in ["project-x", "project-y"] {
        let dir = root.join(project).join("pre-copy");
        fs::create_dir_all(&dir).unwrap();
        fs::write(
            dir.join("pre.json"),
            serde_json::to_vec(&serde_json::json!({
                "instance_id":"pre-copy","name":"copy","signal_state":"inactive",
                "host_process_id":current_host_process_id(),"daw_session_id":"session"
            }))
            .unwrap(),
        )
        .unwrap();
    }
    let engine = KirinHyphaEngine::new(48_000, ChannelLayout::stereo());
    *engine.project_hash_cell.write().unwrap() = "project".into();
    *engine.daw_session_id_cell.write().unwrap() = "session".into();
    let (own, name) = select_live_pre_pair_choice_by_instance_for_post_project_in_session(
        root,
        "pre-current",
        "project",
        "session",
    )
    .unwrap();
    engine
        .pair_binding
        .replace_exact(name.clone(), latch_selected_pre(name, own));
    let saved = engine.paired_pre_locator().unwrap();
    let generation = engine.pair_binding.generation();
    let mut fenced = 0;
    assert_eq!(
        engine.select_pair_candidate_at_with_hook("pre-copy", root, false, || fenced += 1),
        PairCandidateResult::Rejected
    );
    assert_eq!(fenced, 0);
    assert_eq!(engine.paired_pre_locator().unwrap(), saved);
    assert_eq!(engine.pair_binding.generation(), generation);
    assert_eq!(engine.pair_action_notice.read().unwrap().as_deref(),
        Some("Two PRE instances share an identity. Use a fresh PRE instance and select it on the intended measurement track."));
}
