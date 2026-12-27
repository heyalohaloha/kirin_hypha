// TEST ONLY: synthetic PRE snapshots, independent temporary root. No DAW/user files.
use kirin_measure::pairing_scope::{
    enumerate_live_pre_pair_choices_for_post_project_in_session,
    resolve_published_pair_claim_for_arm,
    select_live_pre_pair_choice_by_instance_for_post_project_in_session,
};
use std::path::Path;
fn pre(root: &Path, project: &str, id: &str, name: &str, host: u32, daw: &str) {
    let p = root.join(project).join(id);
    std::fs::create_dir_all(&p).unwrap();
    let blob = serde_json::json!({"v":2,"role":"PRE","instance_id":id,"name":name,
      "signal_state":"active","t":chrono::Utc::now().to_rfc3339(),"lufs_m":-14.0,
      "true_peak":-1.0,"crest":12.0,"host_process_id":host,"daw_session_id":daw});
    std::fs::write(p.join("pre.json"), serde_json::to_vec(&blob).unwrap()).unwrap();
}
#[test]
fn duplicate_exact_id_across_live_project_shelves_is_not_first_match() {
    let root = tempfile::tempdir().unwrap();
    let p = root.path();
    let host = std::process::id();
    // Intentionally identical IDs with distinct paths and project identity.
    pre(p, "project-a", "cloned-id", "2Mix", host, "instance-daw-a");
    pre(p, "project-b", "cloned-id", "2Mix", host, "instance-daw-b");
    let choices =
        enumerate_live_pre_pair_choices_for_post_project_in_session(p, "post-project", "post-daw");
    assert_eq!(
        choices
            .iter()
            .filter(|x| x.instance_id == "cloned-id")
            .count(),
        2
    );
    assert!(
        select_live_pre_pair_choice_by_instance_for_post_project_in_session(
            p,
            "cloned-id",
            "post-project",
            "post-daw"
        )
        .is_none()
    );
    assert!(resolve_published_pair_claim_for_arm(
        p,
        Some("2Mix"),
        Some("cloned-id"),
        "post-project",
        "post-daw"
    )
    .is_none());
    // Distinct IDs with the same visible name remain explicitly selectable.
    pre(p, "project-c", "other-id", "2Mix", host, "instance-daw-c");
    let (selected, _) = select_live_pre_pair_choice_by_instance_for_post_project_in_session(
        p,
        "other-id",
        "post-project",
        "post-daw",
    )
    .unwrap();
    assert_eq!(selected.instance_id, "other-id");
}

#[test]
fn duplicate_id_priorities_ignore_creation_order_and_do_not_choose_stale() {
    for reverse in [false, true] {
        for case in 0..5 {
            let root = tempfile::tempdir().unwrap();
            let p = root.path();
            let host = std::process::id();
            // One runtime is the intended current-project/session candidate.
            let (a_proj, a_daw, b_proj, b_daw, post_proj, post_daw, expected) = match case {
                0 => (
                    "project-a",
                    "daw-a",
                    "project-b",
                    "daw-b",
                    "project-a",
                    "daw-b",
                    Some("project-a"),
                ),
                1 => (
                    "project-a",
                    "daw-a",
                    "project-b",
                    "daw-b",
                    "post",
                    "daw-b",
                    Some("project-b"),
                ),
                2 => (
                    "project-a",
                    "daw-shared",
                    "project-b",
                    "daw-shared",
                    "post",
                    "daw-shared",
                    None,
                ),
                3 => (
                    "project-a",
                    "daw-a",
                    "project-b",
                    "daw-b",
                    "post",
                    "unknown",
                    Some("project-b"),
                ),
                _ => (
                    "project-a",
                    "daw-a",
                    "project-b",
                    "daw-b",
                    "post",
                    "unknown",
                    Some("project-b"),
                ),
            };
            let mut order = [(a_proj, a_daw), (b_proj, b_daw)];
            if reverse {
                order.reverse();
            }
            for (project, daw) in order {
                pre(p, project, "cloned-id", "2Mix", host, daw);
            }
            if case == 3 {
                let path = p.join(a_proj).join("cloned-id").join("pre.json");
                let mut v: serde_json::Value =
                    serde_json::from_slice(&std::fs::read(&path).unwrap()).unwrap();
                v["t"] = "2000-01-01T00:00:00Z".into();
                std::fs::write(&path, serde_json::to_vec(&v).unwrap()).unwrap();
                std::fs::File::options()
                    .write(true)
                    .open(&path)
                    .unwrap()
                    .set_times(std::fs::FileTimes::new().set_modified(std::time::UNIX_EPOCH))
                    .unwrap();
            }
            if case == 4 {
                std::fs::remove_file(p.join(a_proj).join("cloned-id").join("pre.json")).unwrap();
            }
            let chosen = select_live_pre_pair_choice_by_instance_for_post_project_in_session(
                p,
                "cloned-id",
                post_proj,
                post_daw,
            );
            assert_eq!(
                chosen
                    .as_ref()
                    .and_then(|(x, _)| x.project_dir.file_name())
                    .and_then(|x| x.to_str()),
                expected,
                "shape {case} reverse {reverse}"
            );
            let claim = resolve_published_pair_claim_for_arm(
                p,
                Some("2Mix"),
                Some("cloned-id"),
                post_proj,
                post_daw,
            );
            assert_eq!(
                claim
                    .as_ref()
                    .and_then(|x| x.project_dir.file_name())
                    .and_then(|x| x.to_str()),
                expected
            );
        }
    }
}
