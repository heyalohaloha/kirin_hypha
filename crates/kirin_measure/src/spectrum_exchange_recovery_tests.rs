#[cfg(not(windows))]
use super::integration_tests::{push_stereo_pair_in_blocks, serve_pre};
use super::*;
use std::thread;
// `frame()` は `spectrum_exchange_view_tests.rs` が持つ（同じ親の兄弟モジュール）。
// 同じ helper を 2 か所に置かない。
use super::view_tests::frame;

fn perceptual_frame(end: i64, value: f64) -> crate::PerceptualFrame {
    crate::PerceptualFrame {
        schema_version: crate::PERCEPTUAL_SCHEMA_VERSION,
        sample_rate: 48_000,
        aperture_samples: 4_800,
        presentation_end_samples: end,
        state_epoch_samples: 0,
        generation: 7,
        channel_mode: SpectrumChannelMode::Lr,
        channels: 2,
        sharpness: value,
        psb: None,
    }
}

#[test]
fn normal_io_supervisor_renews_freq_and_sharp_requests_when_worker_stops_progressing() {
    let temp = tempfile::tempdir().unwrap();
    for (suffix, mode) in [
        ("freq", AnalysisViewMode::Spectrum),
        ("sharp", AnalysisViewMode::Perceptual),
    ] {
        let pre_dir = temp.path().join(suffix).join("pre");
        let pre_json = pre_dir.join("pre.json");
        crate::atomic_file::write_bytes_atomic(&pre_json, b"{}").unwrap();
        let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
        let coordinator = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
        let target = SpectrumTarget::from_pre_json("pre".to_string(), &pre_json).unwrap();

        assert!(coordinator.set_post_analysis_mode(mode));
        coordinator.set_post_visible(true);
        coordinator.service_post_endpoint("post", Some(target.clone()), "Mix");
        let first = read_request(&pre_dir).unwrap();
        assert_eq!(first.analysis_mode, mode as u8);
        coordinator
            .exchange_worker
            .pause_dedicated_ticks_for_test(true);
        thread::sleep(REQUEST_RENEW_INTERVAL + Duration::from_millis(25));

        // One call may observe the last published update; the following unchanged 10 Hz calls
        // cross the watchdog boundary without starting a second Analysis owner.
        for _ in 0..=crate::spectrum_exchange_worker::SUPERVISOR_STALL_SERVICE_TICKS {
            coordinator.service_post_endpoint("post", Some(target.clone()), "Mix");
        }
        let renewed = read_request(&pre_dir).unwrap();
        assert!(renewed.expires_at_unix_ms > first.expires_at_unix_ms);
        assert_eq!(renewed.requested_by_post_instance_id, "post");
        assert_eq!(renewed.request_id, first.request_id);
        assert_eq!(renewed.analysis_mode, mode as u8);
        assert!(runtime.is_enabled());

        coordinator
            .exchange_worker
            .pause_dedicated_ticks_for_test(false);
        coordinator.set_post_visible(false);
        coordinator.shutdown();
        runtime.shutdown_and_join();
    }
}

#[test]
fn failed_worker_attempts_do_not_hide_a_stalled_request_from_the_supervisor() {
    let temp = tempfile::tempdir().unwrap();
    let pre_dir = temp.path().join("pre");
    let pre_json = pre_dir.join("pre.json");
    crate::atomic_file::write_bytes_atomic(&pre_json, b"{}").unwrap();
    let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    let coordinator = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
    let target = SpectrumTarget::from_pre_json("pre".to_string(), &pre_json).unwrap();

    coordinator.set_post_visible(true);
    coordinator.service_post_endpoint("post", Some(target.clone()), "Mix");
    let first = read_request(&pre_dir).unwrap();
    coordinator
        .exchange_worker
        .fail_dedicated_ticks_for_test(true);
    thread::sleep(REQUEST_RENEW_INTERVAL + Duration::from_millis(50));

    for _ in 0..=crate::spectrum_exchange_worker::SUPERVISOR_STALL_SERVICE_TICKS {
        coordinator.service_post_endpoint("post", Some(target.clone()), "Mix");
    }
    let renewed = read_request(&pre_dir).unwrap();
    assert!(renewed.expires_at_unix_ms > first.expires_at_unix_ms);
    assert_eq!(renewed.request_id, first.request_id);

    coordinator
        .exchange_worker
        .fail_dedicated_ticks_for_test(false);
    coordinator.set_post_visible(false);
    coordinator.shutdown();
    runtime.shutdown_and_join();
}

#[test]
#[cfg(not(windows))]
fn failed_pre_snapshot_write_is_not_reported_as_exchange_progress() {
    let temp = tempfile::tempdir().unwrap();
    let pre_dir = temp.path().join("pre");
    let pre_json = pre_dir.join("pre.json");
    crate::atomic_file::write_bytes_atomic(&pre_json, b"{}").unwrap();
    let pre_runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    let post_runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    let pre = SpectrumCoordinator::new(48_000, Arc::clone(&pre_runtime));
    let post = SpectrumCoordinator::new(48_000, Arc::clone(&post_runtime));
    let target = SpectrumTarget::from_pre_json("pre".to_string(), &pre_json).unwrap();

    post.set_post_visible(true);
    assert!(serve_pre(&pre, &post, &target));

    let frames = 9_600_usize;
    let mut samples = Vec::with_capacity(frames * 2);
    for index in 0..frames {
        let sample = (std::f32::consts::TAU * 1_000.0 * index as f32 / 48_000.0).sin();
        samples.extend_from_slice(&[sample, -sample]);
    }
    push_stereo_pair_in_blocks(&pre_runtime, &post_runtime, &samples, &samples);
    assert_eq!(
        pre_runtime
            .try_history()
            .unwrap()
            .newest()
            .unwrap()
            .presentation_end_samples,
        frames as i64
    );

    // Cross the real lease deliberately, then renew before the I/O fault. Otherwise a false
    // tick could merely mean an expired request, and a slow host would test the wrong boundary.
    thread::sleep(Duration::from_millis(REQUEST_LEASE_MS as u64 + 50));
    assert!(validated_request(&pre_dir, "pre", 48_000, unix_ms_now()).is_none());
    assert!(post.post_tick("post", Some(target.clone())));
    assert!(validated_request(&pre_dir, "pre", 48_000, unix_ms_now()).is_some());

    fs::create_dir_all(snapshot_path(&pre_dir)).unwrap();
    assert!(!serve_pre(&pre, &post, &target));
    assert!(pre
        .pre_session
        .lock()
        .unwrap()
        .as_ref()
        .unwrap()
        .last_written_end
        .is_none());
    fs::remove_dir(snapshot_path(&pre_dir)).unwrap();
    thread::sleep(REQUEST_RENEW_INTERVAL);
    assert!(serve_pre(&pre, &post, &target));
    assert_eq!(
        read_snapshot(&pre_dir)
            .unwrap()
            .history
            .newest()
            .unwrap()
            .presentation_end_samples,
        frames as i64
    );

    pre.shutdown();
    post.shutdown();
    pre_runtime.shutdown_and_join();
    post_runtime.shutdown_and_join();
}

#[test]
fn transient_exchange_gap_holds_freq_and_sharp_presentations_until_the_lease_boundary() {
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
        started_at: None,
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
    session.started_at = Some(now - WARMUP_LIMIT);

    let mut pre_spectrum = SpectrumHistory::with_capacity();
    let mut post_spectrum = SpectrumHistory::with_capacity();
    pre_spectrum.push(frame(4_800, -20.0));
    post_spectrum.push(frame(4_800, -14.0));
    store_joined_spectrum(
        &coordinator,
        &mut session,
        now,
        Some(&post_spectrum),
        Some(&pre_spectrum),
    );
    let active_freq = coordinator.try_view().unwrap();
    assert_eq!(active_freq.status, SpectrumViewStatus::Active);
    assert!(active_freq.difference.is_some());
    store_joined_spectrum(
        &coordinator,
        &mut session,
        now + PRESENTATION_HOLD - Duration::from_millis(1),
        Some(&post_spectrum),
        None,
    );
    assert_eq!(coordinator.try_view().unwrap(), active_freq);
    store_joined_spectrum(
        &coordinator,
        &mut session,
        now + PRESENTATION_HOLD,
        Some(&post_spectrum),
        None,
    );
    assert_eq!(
        coordinator.try_view().unwrap().status,
        SpectrumViewStatus::Unavailable
    );
    assert!(coordinator.try_view().unwrap().difference.is_none());
    assert_eq!(
        coordinator
            .try_view()
            .unwrap()
            .spectrum_timeline
            .frames()
            .count(),
        0
    );

    let mut pre_perceptual = crate::PerceptualHistory::with_capacity();
    let mut post_perceptual = crate::PerceptualHistory::with_capacity();
    pre_perceptual.push(perceptual_frame(4_800, 1.0));
    post_perceptual.push(perceptual_frame(4_800, 1.4));
    assert!(runtime.set_analysis_mode(AnalysisViewMode::Perceptual));
    session.analysis_mode = AnalysisViewMode::Perceptual;
    session.last_presented_at = None;
    session.last_presented_end_samples = None;
    let sharp_now = now + PRESENTATION_HOLD + Duration::from_secs(1);
    store_joined_perceptual(
        &coordinator,
        &mut session,
        sharp_now,
        Some(&post_perceptual),
        Some(&pre_perceptual),
        runtime.analysis_clock_token(),
    );
    let active_sharp = coordinator.try_view().unwrap();
    assert_eq!(active_sharp.status, SpectrumViewStatus::Active);
    assert!(active_sharp.perceptual_timeline.frames().len() > 0);
    store_joined_perceptual(
        &coordinator,
        &mut session,
        sharp_now + PRESENTATION_HOLD / 2,
        Some(&post_perceptual),
        None,
        runtime.analysis_clock_token(),
    );
    assert_eq!(coordinator.try_view().unwrap(), active_sharp);

    coordinator.shutdown();
    runtime.shutdown_and_join();
}

#[test]
fn repeated_stale_exact_endpoint_does_not_extend_the_gap_hold() {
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
    pre.push(frame(4_800, -20.0));
    post.push(frame(4_800, -14.0));
    store_joined_spectrum(&coordinator, &mut session, now, Some(&post), Some(&pre));
    assert_eq!(
        coordinator.try_view().unwrap().status,
        SpectrumViewStatus::Active
    );

    post.push(frame(9_600, -14.0));
    store_joined_spectrum(
        &coordinator,
        &mut session,
        now + PRESENTATION_HOLD / 2,
        Some(&post),
        Some(&pre),
    );
    assert_eq!(
        coordinator.try_view().unwrap().status,
        SpectrumViewStatus::Active
    );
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

    coordinator.shutdown();
    runtime.shutdown_and_join();
}

#[test]
fn stationary_exact_endpoint_remains_visible_when_both_sides_stop() {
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
    pre.push(frame(4_800, -20.0));
    post.push(frame(4_800, -14.0));
    store_joined_spectrum(&coordinator, &mut session, now, Some(&post), Some(&pre));
    let held = coordinator.try_view().unwrap();
    assert_eq!(held.status, SpectrumViewStatus::Active);
    assert!(held.difference.is_some());
    store_joined_spectrum(
        &coordinator,
        &mut session,
        now + PRESENTATION_HOLD + Duration::from_secs(1),
        Some(&post),
        Some(&pre),
    );
    assert_eq!(coordinator.try_view().unwrap(), held);

    coordinator.shutdown();
    runtime.shutdown_and_join();
}

#[path = "spectrum_exchange_transport_recovery_tests.rs"]
mod transport_recovery;

#[path = "spectrum_exchange_first_pair_loop_tests.rs"]
mod first_pair_loop;

#[path = "spectrum_exchange_first_pair_heard_tests.rs"]
mod first_pair_heard_tests;
