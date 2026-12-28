/// Explicit Record reclaims only the current project's bounded (max 12) stale lease registry.
/// No startup, UI timer or global-history sweep participates in the recovery path.
#[test]
#[ignore = "slow: HOME/TMPDIR + io_thread filesystem; bounded stale lease reclaim on Record (sets env)"]
fn b127_record_reclaims_bounded_stale_leases_before_cap() {
    let (home, tmp, _sandbox) = b127_isolate("stale12");
    let puid = "puid-b127-stale";
    let base = home.join("Library/Application Support/Kirin OS/plugin_data");

    let pre = b127_spawn_pre(puid, &tmp);
    let post = KirinHyphaEngine::new(SR, ChannelLayout::stereo());
    post.set_license(0);
    post.set_identity(
        "iid-stale-record".into(),
        puid.into(),
        "".into(),
        "mix".into(),
    );
    post.enable_post_writes();
    post.set_signal_state(1);
    post.set_pair_target("mix".to_string());
    for _ in 0..8 {
        post.push_samples(&[], 2);
        sleep(Duration::from_millis(40));
    }

    let stale_dir = base.join(puid).join("record_reservation");
    std::fs::create_dir_all(&stale_dir).unwrap();
    for i in 0..12 {
        let pre = format!("stale-pre-{i}");
        let post_iid = format!("stale-post-{i}");
        let stale_path = stale_dir.join(format!("{pre}__{post_iid}.json"));
        std::fs::write(
            &stale_path,
            format!(
                r#"{{"pre_instance_id":"{pre}","post_instance_id":"{post_iid}","reserved_at":"2026-01-01T00:00:00Z"}}"#
            ),
        )
        .unwrap();
        let file = std::fs::OpenOptions::new()
            .write(true)
            .open(stale_path)
            .unwrap();
        file.set_times(std::fs::FileTimes::new().set_modified(SystemTime::UNIX_EPOCH))
            .unwrap();
    }
    assert_eq!(kirin_measure::reservation::count_frames(&base, puid), 12);

    assert!(
        post.start_record_fixture(),
        "stale orphan frames must not block a valid record after sweep"
    );
    wait_for_record_ready(&pre, &post, "Record after bounded stale-lease reclaim");
    assert_eq!(
        kirin_measure::reservation::count_frames(&base, puid),
        1,
        "sweep removes 12 stale orphans and record leaves only the concrete current pairing"
    );

    drop(post);
    let _ = std::fs::remove_dir_all(home.parent().unwrap());
}
