//! Transport boundary and request-failure recovery fixtures.
use super::*;

#[test]
fn confirmed_backwards_transport_boundary_restarts_the_freq_timeline() {
    let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    runtime.observe_legacy_presentation_for_test();
    let coordinator = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
    let mut session = PostSession {
        request_id: Uuid::new_v4(),
        authority_revision: 1,
        attack_origin: None,
        target: None,
        last_renewed: None,
        last_renewal_attempt: None,
        started_at: Some(Instant::now() - WARMUP_LIMIT),
        last_presented_at: None,
        last_presented_end_samples: None,
        post_spectrum_receipt: None,
        spectrum_pair_clock_seen: false,
        perceptual_clock_wait: None,
        spectrum_wrap: None,
        spectrum_first_lap: None,
        analysis_mode: AnalysisViewMode::Spectrum,
        channel_mode: SpectrumChannelMode::Lr,
        spectrum_scope: SpectrumScope::Full,
        state_epoch_samples: None,
    };
    let now = Instant::now();
    let mut pre = SpectrumHistory::with_capacity();
    let mut post = SpectrumHistory::with_capacity();
    pre.push(frame(480_000, -20.0));
    post.push(frame(480_000, -14.0));
    store_joined_spectrum(&coordinator, &mut session, now, Some(&post), Some(&pre));
    assert_eq!(
        coordinator
            .try_view()
            .unwrap()
            .difference
            .unwrap()
            .presentation_end_samples,
        480_000
    );

    // Both newest histories now agree on a lower endpoint. This is a factual transport boundary,
    // not one delayed worker result, and must replace the old UI-recovery generation.
    pre.push(frame(4_800, -18.0));
    post.push(frame(4_800, -12.0));
    store_joined_spectrum(
        &coordinator,
        &mut session,
        now + Duration::from_millis(34),
        Some(&post),
        Some(&pre),
    );
    let restarted = coordinator.try_view().unwrap();
    assert_eq!(restarted.status, SpectrumViewStatus::Active);
    assert_eq!(
        restarted
            .difference
            .as_ref()
            .unwrap()
            .presentation_end_samples,
        4_800
    );
    assert_eq!(
        restarted
            .spectrum_timeline
            .frames()
            .map(|frame| frame.presentation_end_samples)
            .collect::<Vec<_>>(),
        vec![4_800]
    );

    coordinator.shutdown();
    runtime.shutdown_and_join();
}

// A short loop: after a missed history read dropped the lease, POST alone wraps and comes back
// to the endpoint that was shown, while the PRE publication is still the previous lap.
#[test]
fn one_sided_loop_wrap_waits_for_the_other_side_before_showing_the_same_endpoint() {
    verify_one_sided_wrap(true);
}

#[test]
fn one_sided_loop_wrap_between_reads_cannot_reuse_the_previous_pair() {
    verify_one_sided_wrap(false);
}

fn verify_one_sided_wrap(read_midpoint: bool) {
    let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    runtime.observe_legacy_presentation_for_test();
    let coordinator = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
    let mut session = PostSession {
        request_id: Uuid::new_v4(),
        authority_revision: 1,
        attack_origin: None,
        target: None,
        last_renewed: None,
        last_renewal_attempt: None,
        started_at: Some(Instant::now() - WARMUP_LIMIT),
        last_presented_at: None,
        last_presented_end_samples: None,
        post_spectrum_receipt: None,
        spectrum_pair_clock_seen: false,
        perceptual_clock_wait: None,
        spectrum_wrap: None,
        spectrum_first_lap: None,
        analysis_mode: AnalysisViewMode::Spectrum,
        channel_mode: SpectrumChannelMode::Lr,
        spectrum_scope: SpectrumScope::Full,
        state_epoch_samples: None,
    };
    let now = Instant::now();
    let tick = |n: u32| now + Duration::from_millis(34 * u64::from(n));
    let mut pre = SpectrumHistory::with_capacity();
    let mut post = SpectrumHistory::with_capacity();
    // Previous lap: both sides carry the same level, so the chain difference is 0 dB.
    for end in [8_000, 9_600] {
        pre.push(frame(end, -20.0));
        post.push(frame(end, -20.0));
    }
    store_joined_spectrum(&coordinator, &mut session, now, Some(&post), Some(&pre));
    let shown = coordinator.try_view().unwrap().difference.unwrap();
    assert_eq!(shown.presentation_end_samples, 9_600);
    assert!(shown.raw_db.iter().all(|value| value.abs() < 1.0e-3));

    // The missed read: the lease is dropped, the rollback boundary stays.
    session.last_presented_at = None;
    let stamp = coordinator.runtime.analysis_clock_token();
    coordinator.store_spectrum_view(SpectrumViewStatus::Unavailable, None, Some((&post, stamp)));

    // Next lap, 6 dB lower on both sides. Only POST has arrived.
    post.push(frame(8_000, -26.0));
    if read_midpoint {
        store_joined_spectrum(&coordinator, &mut session, tick(1), Some(&post), Some(&pre));
        assert!(coordinator.try_view().unwrap().difference.is_none());
    }
    post.push(frame(9_600, -26.0));
    store_joined_spectrum(&coordinator, &mut session, tick(2), Some(&post), Some(&pre));
    assert!(
        coordinator.try_view().unwrap().difference.is_none(),
        "this lap's POST must not be compared with the previous lap's PRE"
    );
    // Asking again changes nothing while PRE has published nothing new.
    store_joined_spectrum(&coordinator, &mut session, tick(3), Some(&post), Some(&pre));
    assert!(coordinator.try_view().unwrap().difference.is_none());

    // PRE publishes the new lap. The same endpoint is now one lap on both sides.
    pre.push(frame(8_000, -26.0));
    store_joined_spectrum(&coordinator, &mut session, tick(4), Some(&post), Some(&pre));
    assert!(coordinator.try_view().unwrap().difference.is_none());
    pre.push(frame(9_600, -26.0));
    // PRE comes through the real snapshot codec; a worker-local identity alone is insufficient.
    let wire = encode_snapshot(session.request_id, SpectrumClockKind::Presentation, &pre);
    let remote = codec::decode_snapshot(&wire).unwrap();
    store_joined_spectrum(
        &coordinator,
        &mut session,
        tick(5),
        Some(&post),
        Some(&remote.history),
    );
    let view = coordinator.try_view().unwrap();
    assert_eq!(view.status, SpectrumViewStatus::Active);
    let joined = view.difference.unwrap();
    assert_eq!(joined.presentation_end_samples, 9_600);
    assert!(joined.raw_db.iter().all(|value| value.abs() < 1.0e-3));
    assert!(joined
        .post_dbfs
        .iter()
        .all(|value| (value + 26.0).abs() < 1.0e-3));
    assert!(joined
        .pre_dbfs
        .iter()
        .all(|value| (value + 26.0).abs() < 1.0e-3));

    coordinator.shutdown();
    runtime.shutdown_and_join();
}

#[test]
fn contention_without_a_wrap_shows_the_same_endpoint_again() {
    let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    runtime.observe_legacy_presentation_for_test();
    let coordinator = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
    let mut session = PostSession {
        request_id: Uuid::new_v4(),
        authority_revision: 1,
        attack_origin: None,
        target: None,
        last_renewed: None,
        last_renewal_attempt: None,
        started_at: Some(Instant::now() - WARMUP_LIMIT),
        last_presented_at: None,
        last_presented_end_samples: None,
        post_spectrum_receipt: None,
        spectrum_pair_clock_seen: false,
        perceptual_clock_wait: None,
        spectrum_wrap: None,
        spectrum_first_lap: None,
        analysis_mode: AnalysisViewMode::Spectrum,
        channel_mode: SpectrumChannelMode::Lr,
        spectrum_scope: SpectrumScope::Full,
        state_epoch_samples: None,
    };
    let now = Instant::now();
    let mut pre = SpectrumHistory::with_capacity();
    let mut post = SpectrumHistory::with_capacity();
    pre.push(frame(9_600, -20.0));
    post.push(frame(9_600, -14.0));
    store_joined_spectrum(&coordinator, &mut session, now, Some(&post), Some(&pre));
    session.last_presented_at = None;
    let stamp = coordinator.runtime.analysis_clock_token();
    coordinator.store_spectrum_view(SpectrumViewStatus::Unavailable, None, Some((&post, stamp)));
    store_joined_spectrum(
        &coordinator,
        &mut session,
        now + Duration::from_millis(34),
        Some(&post),
        Some(&pre),
    );
    let view = coordinator.try_view().unwrap();
    assert_eq!(view.difference.unwrap().presentation_end_samples, 9_600);

    coordinator.shutdown();
    runtime.shutdown_and_join();
}

#[test]
fn staggered_backwards_transport_workers_restart_freq_at_their_exact_intersection() {
    let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    runtime.observe_legacy_presentation_for_test();
    let coordinator = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
    let mut session = PostSession {
        request_id: Uuid::new_v4(),
        authority_revision: 1,
        attack_origin: None,
        target: None,
        last_renewed: None,
        last_renewal_attempt: None,
        started_at: Some(Instant::now() - WARMUP_LIMIT),
        last_presented_at: None,
        last_presented_end_samples: None,
        post_spectrum_receipt: None,
        spectrum_pair_clock_seen: false,
        perceptual_clock_wait: None,
        spectrum_wrap: None,
        spectrum_first_lap: None,
        analysis_mode: AnalysisViewMode::Spectrum,
        channel_mode: SpectrumChannelMode::Lr,
        spectrum_scope: SpectrumScope::Full,
        state_epoch_samples: None,
    };
    let now = Instant::now();
    let mut pre = SpectrumHistory::with_capacity();
    let mut post = SpectrumHistory::with_capacity();
    pre.push(frame(480_000, -20.0));
    post.push(frame(480_000, -14.0));
    store_joined_spectrum(&coordinator, &mut session, now, Some(&post), Some(&pre));

    // PRE is one cadence ahead after a backwards seek. Both sides have crossed the old
    // endpoint, and 4,800 is their newest exact intersection.
    pre.push(frame(4_800, -19.0));
    pre.push(frame(6_400, -18.0));
    post.push(frame(4_800, -13.0));
    store_joined_spectrum(
        &coordinator,
        &mut session,
        now + Duration::from_millis(34),
        Some(&post),
        Some(&pre),
    );
    let restarted = coordinator.try_view().unwrap();
    assert_eq!(restarted.status, SpectrumViewStatus::Active);
    assert_eq!(
        restarted
            .difference
            .as_ref()
            .unwrap()
            .presentation_end_samples,
        4_800
    );
    assert_eq!(
        restarted
            .spectrum_timeline
            .frames()
            .map(|frame| frame.presentation_end_samples)
            .collect::<Vec<_>>(),
        vec![4_800]
    );
    assert_eq!(session.last_presented_end_samples, Some(4_800));

    coordinator.shutdown();
    runtime.shutdown_and_join();
}

#[test]
fn one_sided_lower_freq_result_cannot_move_the_presentation_backwards() {
    let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    runtime.observe_legacy_presentation_for_test();
    let coordinator = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
    let mut session = PostSession {
        request_id: Uuid::new_v4(),
        authority_revision: 1,
        attack_origin: None,
        target: None,
        last_renewed: None,
        last_renewal_attempt: None,
        started_at: Some(Instant::now() - WARMUP_LIMIT),
        last_presented_at: None,
        last_presented_end_samples: None,
        post_spectrum_receipt: None,
        spectrum_pair_clock_seen: false,
        perceptual_clock_wait: None,
        spectrum_wrap: None,
        spectrum_first_lap: None,
        analysis_mode: AnalysisViewMode::Spectrum,
        channel_mode: SpectrumChannelMode::Lr,
        spectrum_scope: SpectrumScope::Full,
        state_epoch_samples: None,
    };
    let now = Instant::now();
    let mut pre = SpectrumHistory::with_capacity();
    let mut post = SpectrumHistory::with_capacity();
    pre.push(frame(480_000, -20.0));
    post.push(frame(480_000, -14.0));
    store_joined_spectrum(&coordinator, &mut session, now, Some(&post), Some(&pre));
    let original = coordinator.try_view().unwrap();
    assert_eq!(original.status, SpectrumViewStatus::Active);
    assert!(original.difference.is_some());

    // A lower POST frame can match an old PRE history point while PRE's newest endpoint still
    // belongs to the current run. This is not enough evidence to replace the display.
    pre.push(frame(4_800, -19.0));
    pre.push(frame(481_600, -18.0));
    post.push(frame(4_800, -13.0));
    store_joined_spectrum(
        &coordinator,
        &mut session,
        now + Duration::from_millis(34),
        Some(&post),
        Some(&pre),
    );
    assert_eq!(coordinator.try_view().unwrap(), original);
    assert_eq!(session.last_presented_end_samples, Some(480_000));
    store_joined_spectrum(
        &coordinator,
        &mut session,
        now + PRESENTATION_HOLD + Duration::from_millis(1),
        Some(&post),
        Some(&pre),
    );
    assert_eq!(
        coordinator.try_view().unwrap().status,
        SpectrumViewStatus::Unavailable
    );
    assert_eq!(session.last_presented_end_samples, Some(480_000));

    coordinator.shutdown();
    runtime.shutdown_and_join();
}

#[test]
fn repeated_stale_sharpness_endpoint_does_not_extend_the_gap_hold() {
    let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    assert!(runtime.set_analysis_mode(AnalysisViewMode::Perceptual));
    runtime.observe_legacy_presentation_for_test();
    let coordinator = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
    let mut session = PostSession {
        request_id: Uuid::new_v4(),
        authority_revision: 1,
        attack_origin: None,
        target: None,
        last_renewed: None,
        last_renewal_attempt: None,
        started_at: Some(Instant::now() - WARMUP_LIMIT),
        last_presented_at: None,
        last_presented_end_samples: None,
        post_spectrum_receipt: None,
        spectrum_pair_clock_seen: false,
        perceptual_clock_wait: None,
        spectrum_wrap: None,
        spectrum_first_lap: None,
        analysis_mode: AnalysisViewMode::Perceptual,
        channel_mode: SpectrumChannelMode::Lr,
        spectrum_scope: SpectrumScope::Full,
        state_epoch_samples: Some(0),
    };
    let now = Instant::now();
    let mut pre = crate::PerceptualHistory::with_capacity();
    let mut post = crate::PerceptualHistory::with_capacity();
    pre.push(perceptual_frame(4_800, 1.0));
    post.push(perceptual_frame(4_800, 1.4));
    let publish = |session: &mut PostSession, now, post: &_, pre: &_| {
        store_joined_perceptual(
            &coordinator,
            session,
            now,
            Some(post),
            Some(pre),
            runtime.analysis_clock_token(),
        );
    };
    publish(&mut session, now, &post, &pre);
    let active = coordinator.try_view().unwrap();
    assert_eq!(active.status, SpectrumViewStatus::Active);
    assert_eq!(active.perceptual_timeline.frames().len(), 1);

    post.push(perceptual_frame(9_600, 1.5));
    publish(&mut session, now + PRESENTATION_HOLD / 2, &post, &pre);
    assert_eq!(coordinator.try_view().unwrap(), active);
    publish(
        &mut session,
        now + PRESENTATION_HOLD + Duration::from_millis(1),
        &post,
        &pre,
    );
    assert_eq!(
        coordinator.try_view().unwrap().status,
        SpectrumViewStatus::Unavailable
    );

    coordinator.shutdown();
    runtime.shutdown_and_join();
}

#[test]
#[cfg(not(windows))]
fn transient_request_renewal_failure_keeps_the_last_view_and_analysis_runtime_alive() {
    let temp = tempfile::tempdir().unwrap();
    let pre_dir = temp.path().join("pre");
    let pre_json = pre_dir.join("pre.json");
    crate::atomic_file::write_bytes_atomic(&pre_json, b"{}").unwrap();
    let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    let coordinator = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
    let target = SpectrumTarget::from_pre_json("pre".to_string(), &pre_json).unwrap();

    coordinator.set_post_visible(true);
    assert!(coordinator.post_tick("post", Some(target.clone())));
    coordinator.store_view(SpectrumViewStatus::Active, None, None);
    let held = coordinator.try_view().unwrap();
    let spectrum_dir = pre_dir.join("spectrum");
    fs::remove_dir_all(&spectrum_dir).unwrap();
    fs::write(&spectrum_dir, b"block request renewal").unwrap();
    thread::sleep(REQUEST_RENEW_INTERVAL + Duration::from_millis(25));

    assert!(!coordinator.post_tick("post", Some(target)));
    assert!(runtime.is_enabled());
    assert_eq!(coordinator.try_view().unwrap(), held);

    fs::remove_file(spectrum_dir).unwrap();
    coordinator.shutdown();
    runtime.shutdown_and_join();
}

#[test]
#[cfg(not(windows))]
fn request_write_failure_is_unavailable_and_does_not_leave_fft_running() {
    let temp = tempfile::tempdir().unwrap();
    let blocked = temp.path().join("not-a-directory");
    fs::write(&blocked, b"file").unwrap();
    let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    let coordinator = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
    coordinator.set_post_visible(true);
    coordinator.post_tick(
        "post",
        Some(SpectrumTarget {
            pre_instance_id: "pre".to_string(),
            instance_dir: blocked,
        }),
    );
    assert!(!runtime.is_enabled());
    assert_eq!(
        coordinator.try_view().unwrap().status,
        SpectrumViewStatus::Unavailable
    );
    coordinator.shutdown();
    runtime.shutdown_and_join();
}

#[test]
fn oversized_request_and_snapshot_are_rejected_before_reading_payloads() {
    let temp = tempfile::tempdir().unwrap();
    let spectrum_dir = temp.path().join("spectrum");
    fs::create_dir_all(&spectrum_dir).unwrap();
    fs::write(
        spectrum_dir.join("request.json"),
        vec![b' '; REQUEST_MAX_BYTES as usize + 1],
    )
    .unwrap();
    fs::write(
        spectrum_dir.join("pre.bin"),
        vec![0_u8; SNAPSHOT_MAX_BYTES as usize + 1],
    )
    .unwrap();
    assert!(read_request(temp.path()).is_none());
    assert!(read_snapshot(temp.path()).is_none());
}
