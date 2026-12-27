use super::*;

fn await_exchange(coordinator: &SpectrumCoordinator) {
    let ticket = coordinator
        .request_exchange_tick_for_test()
        .expect("the isolated exchange worker started");
    assert!(
        coordinator.wait_exchange_tick_for_test(ticket, EVENTUAL),
        "the isolated exchange worker did not acknowledge this tick"
    );
}

#[test]
fn isolated_worker_advances_exact_pair_without_reentering_normal_io() {
    let temp = tempfile::tempdir().unwrap();
    let pre_dir = temp.path().join("project").join("pre");
    let pre_json = pre_dir.join("pre.json");
    crate::atomic_file::write_bytes_atomic(&pre_json, b"{}").unwrap();
    let pre_runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    let post_runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    let pre = SpectrumCoordinator::new(48_000, Arc::clone(&pre_runtime));
    let post = SpectrumCoordinator::new(48_000, Arc::clone(&post_runtime));
    // This test checks real worker ownership and arithmetic, not a wall-clock lease.
    // Its known-fresh lease must not expire because the test thread was descheduled.
    let clock = super::clock::TestClock::new();
    pre.use_test_clock(&clock);
    post.use_test_clock(&clock);
    let target = SpectrumTarget::from_pre_json("pre".to_string(), &pre_json).unwrap();

    post.set_post_visible(true);
    post.service_post_endpoint("post", Some(target), "Mix");
    pre.service_pre_endpoint("pre", &pre_dir);
    assert!(
        pre_runtime.is_enabled(),
        "exact PRE request never became active before audio"
    );
    assert!(
        post_runtime.is_enabled(),
        "exact POST endpoint never became active before audio"
    );

    let frames = 12_800_usize;
    let mut pre_samples = Vec::with_capacity(frames * 2);
    let mut post_samples = Vec::with_capacity(frames * 2);
    for index in 0..frames {
        let sample = (std::f32::consts::TAU * 1_000.0 * index as f32 / 48_000.0).sin();
        pre_samples.extend_from_slice(&[sample, -sample]);
        post_samples.extend_from_slice(&[sample * 0.5, sample * -0.5]);
    }
    push_stereo_pair_in_blocks(&pre_runtime, &post_runtime, &pre_samples, &post_samples);

    // Input worker has already published the accepted analysis blocks.
    // PRE exports its new view before POST reads that generation.
    await_exchange(&post);
    await_exchange(&pre);
    await_exchange(&post);
    let view = post.try_view().unwrap();
    assert_eq!(view.status, SpectrumViewStatus::Active);
    let difference = view.difference.unwrap();
    let strongest = difference
        .display_db
        .iter()
        .enumerate()
        .min_by(|(_, left), (_, right)| left.total_cmp(right))
        .map(|(index, _)| index)
        .unwrap();
    assert!((difference.raw_db[strongest] + 6.0206).abs() < 0.05);

    // Cross the existing renew boundary using the fixture clock. This
    // must update the same owner's request, not a new initial request.
    let first = read_request(&pre_dir).expect("the active PRE lease");
    clock.advance(super::REQUEST_RENEW_INTERVAL + Duration::from_millis(1));
    await_exchange(&post);
    let renewed = read_request(&pre_dir).expect("the renewed PRE lease");
    assert_eq!(
        renewed.request_id, first.request_id,
        "the same owner must renew"
    );
    assert!(renewed.expires_at_unix_ms > first.expires_at_unix_ms);
    assert!(renewed.expires_at_unix_ms > post.clock_unix_ms());
    assert!(pre_runtime.is_enabled());

    post.set_post_visible(false);
    let latest_possible = post.clock_unix_ms().saturating_add(super::REQUEST_LEASE_MS);
    await_exchange(&post);
    if let Some(request) = read_request(&pre_dir) {
        assert!(
            request.expires_at_unix_ms <= latest_possible,
            "a hidden POST renewed"
        );
        assert!(
            request.expires_at_unix_ms <= renewed.expires_at_unix_ms,
            "a hidden POST extended this lease"
        );
    }
    // Let exactly the old request's remaining lifetime elapse, then make
    // both isolated endpoints acknowledge a new tick.
    let remaining = renewed
        .expires_at_unix_ms
        .saturating_sub(post.clock_unix_ms());
    clock.advance(Duration::from_millis(remaining.max(0) as u64 + 1));
    await_exchange(&post);
    await_exchange(&pre);
    assert!(validated_request(&pre_dir, "pre", 48_000, post.clock_unix_ms()).is_none());
    assert!(!pre_runtime.is_enabled());

    pre.shutdown();
    post.shutdown();
    pre_runtime.shutdown_and_join();
    post_runtime.shutdown_and_join();
}
