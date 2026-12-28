use super::*;

fn row(project: &str, id: &str, name: &str, host: u32, daw: &str) -> PreCandidate {
    PreCandidate {
        instance_id: id.into(),
        lufs_m: None,
        true_peak: None,
        crest: None,
        path: PathBuf::from(project).join(id).join("pre.json"),
        name: Some(name.into()),
        host_process_id: Some(host),
        daw_session_id: Some(daw.into()),
    }
}

fn prior_exact_decision(
    root: &Path,
    inventory: &[PreCandidate],
    id: &str,
    project: &str,
    daw: &str,
) -> Option<PathBuf> {
    // This is the base's ordered filter then exact find, using a stable input
    // vector in the test so directory order and clock changes cannot bias it.
    let host = crate::post_candidates::current_host_process_id();
    inventory
        .iter()
        .filter(|c| explicit_candidate_is_in_post_scope(root, c, project, daw, host))
        .find(|c| c.instance_id == id)
        .map(|c| c.path.clone())
}

#[test]
fn exact_projection_preserves_scope_and_order_for_duplicate_name_id_and_other_daw() {
    let root = tempfile::tempdir().unwrap();
    let host = crate::post_candidates::current_host_process_id();
    let other = if host == 1 { 2 } else { host - 1 };
    let inventory = [
        row("project-a", "a", "same", host, "daw-a"),
        row("project-a", "b", "same", host, "daw-a"),
        row("project-b", "a", "same", host, "daw-b"), // duplicate exact ID, preserve prior order
        row("project-b", "other-song", "same", host, "daw-b"),
        row("project-c", "foreign", "same", other, "daw-c"),
    ];
    for id in ["a", "b", "missing", "other-song", "foreign"] {
        let old = prior_exact_decision(root.path(), &inventory, id, "project-a", "daw-a");
        let new = resolve_published_pair_claim_for_arm_from_inventory(
            root.path(),
            &inventory,
            Some("same"),
            Some(id),
            "project-a",
            "daw-a",
        )
        .map(|c| c.pre_json);
        assert_eq!(old, new, "{id}");
    }
    assert!(
        prior_exact_decision(root.path(), &inventory, "foreign", "project-a", "daw-a").is_none()
    );
    assert!(
        prior_exact_decision(root.path(), &inventory, "missing", "project-a", "daw-a").is_none()
    );
}

#[test]
fn old_inventory_display_does_not_replace_fresh_click_after_pre_disappears() {
    let root = tempfile::tempdir().unwrap();
    let d = root.path().join("p").join("a");
    std::fs::create_dir_all(&d).unwrap();
    let file = d.join("pre.json");
    let body = serde_json::json!({
        "instance_id": "a", "name": "same", "signal_state": "active",
        "host_process_id": crate::post_candidates::current_host_process_id(),
        "daw_session_id": "d", "t": chrono::Utc::now().to_rfc3339()
    });
    std::fs::write(&file, body.to_string()).unwrap();
    let menu = enumerate_live_pre_pair_choices(root.path());
    assert!(
        select_live_pre_pair_choice_from_inventory(root.path(), &menu, "a", "p", "d").is_some()
    );
    std::fs::remove_file(&file).unwrap();
    assert!(
        select_live_pre_pair_choice_by_instance_for_post_project_in_session(
            root.path(),
            "a",
            "p",
            "d"
        )
        .is_none()
    );
}

#[test]
fn name_only_claim_does_not_use_stale_or_ambiguous_live_inventory() {
    let root = tempfile::tempdir().unwrap();
    let host = crate::post_candidates::current_host_process_id();
    let inventory = [
        row("p", "a", "same", host, "d"),
        row("p", "b", "same", host, "d"),
    ];
    assert!(resolve_published_pair_claim_for_arm_from_inventory(
        root.path(),
        &inventory,
        Some("same"),
        None,
        "p",
        "d"
    )
    .is_none());
}

#[test]
fn legacy_inventory_matches_original_strict_fresh_unique_and_scope_rules() {
    let root = tempfile::tempdir().unwrap();
    let host = crate::post_candidates::current_host_process_id();
    let other = if host == 1 { 2 } else { host - 1 };
    let now = chrono::Utc::now();
    let old = now - chrono::Duration::seconds(120);
    for (project, id, name, state, pid, daw, stamp) in [
        ("p", "unique", "unique", "active", host, "d", now),
        ("p", "same-a", "same", "active", host, "d", now),
        ("p", "same-b", "same", "active", host, "d", now),
        ("p", "stale", "stale", "active", host, "d", old),
        ("p", "bypassed", "bypassed", "bypassed", host, "d", now),
        ("q", "other-song", "cross", "active", host, "d", now),
        ("r", "foreign", "foreign", "active", other, "z", now),
    ] {
        let dir = root.path().join(project).join(id);
        std::fs::create_dir_all(&dir).unwrap();
        std::fs::write(
            dir.join("pre.json"),
            serde_json::json!({
                "instance_id":id,"name":name,"signal_state":state,"host_process_id":pid,
                "daw_session_id":daw,"t":stamp.to_rfc3339()
            })
            .to_string(),
        )
        .unwrap();
    }
    let p = root.path().join("p").join("post");
    std::fs::create_dir_all(&p).unwrap();
    std::fs::write(
        p.join("post.json"),
        serde_json::json!({
            "instance_id":"post","signal_state":"active","t":now.to_rfc3339(),
            "host_process_id":host,"daw_session_id":"d","pair_pre_name":"cross"
        })
        .to_string(),
    )
    .unwrap();
    let pre = crate::pre_candidates::enumerate_pre_pair_inventory(root.path());
    let post = crate::post_candidates::enumerate_post_pair_inventory(root.path());
    let scope = PairScopeEvidence::with_active_posts(root.path(), post.active.clone());
    for name in [
        "unique", "same", "stale", "bypassed", "cross", "foreign", "missing",
    ] {
        let before = resolve_published_pair_claim_for_arm(root.path(), Some(name), None, "p", "d")
            .map(|x| x.pre_json);
        let after = resolve_owned_claim_from_pair_inventory(
            &scope,
            &pre,
            &post.non_bypassed,
            Some(name),
            None,
            "p",
            "d",
        )
        .map(|x| x.pre_json);
        assert_eq!(before, after, "legacy {name}");
    }
}

#[test]
fn role_inventory_preserves_live_and_active_shelf_freshness_projections() {
    let root = tempfile::tempdir().unwrap();
    let host = crate::post_candidates::current_host_process_id();
    let mut leases = Vec::new();
    for role in ["pre", "post"] {
        for (project, id, state, current, stale, malformed) in [
            ("p", "fresh", "active", true, false, false),
            ("p", "stale-current", "active", true, true, false),
            ("p", "stale-legacy", "active", false, true, false),
            ("p", "bypass", "bypassed", true, false, false),
            ("q", "only-stale-current", "active", true, true, false),
            ("r", "fresh-owner-only", "active", true, false, true),
            ("r", "stale-full", "active", true, true, false),
        ] {
            let ident = format!("{role}-{id}");
            let dir = root.path().join(project).join(&ident);
            std::fs::create_dir_all(&dir).unwrap();
            let mut body = serde_json::json!({
                "instance_id":ident,"name":"track","pair_pre_name":"track",
                "signal_state":state,"host_process_id":host,"daw_session_id":"d",
                "t":chrono::Utc::now().to_rfc3339()
            });
            if current {
                let mut lease = crate::watch_snapshot_lease::WatchSnapshotLease::new();
                lease.bind(&dir).unwrap();
                body["watch_owner_id"] = serde_json::json!(lease.owner_id());
                leases.push(lease);
            }
            if malformed {
                body.as_object_mut().unwrap().remove("instance_id");
            }
            let path = dir.join(format!("{role}.json"));
            std::fs::write(&path, body.to_string()).unwrap();
            if stale {
                let file = std::fs::OpenOptions::new().write(true).open(&path).unwrap();
                file.set_times(std::fs::FileTimes::new().set_modified(
                    std::time::SystemTime::now() - std::time::Duration::from_secs(120),
                ))
                .unwrap();
            }
        }
    }
    let pre = crate::pre_candidates::enumerate_pre_pair_inventory(root.path());
    let post = crate::post_candidates::enumerate_post_pair_inventory(root.path());
    assert_eq!(
        pre.live,
        crate::pre_candidates::enumerate_live_pre_pair_choices(root.path())
    );
    assert_eq!(
        post.live,
        crate::post_candidates::enumerate_live_post_pair_candidates(root.path())
    );
    assert_eq!(
        pre.active
            .into_iter()
            .map(|r| r.candidate)
            .collect::<Vec<_>>(),
        crate::pre_candidates::enumerate_active_pre_pair_candidates(root.path())
    );
    assert_eq!(
        post.active,
        crate::post_candidates::enumerate_active_post_pair_candidates(root.path())
    );
    drop(leases);
}
