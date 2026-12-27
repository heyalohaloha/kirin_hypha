//! Regression: missing presentation latency still permits a same-project-clock FREQ pair.
use super::*;

#[test]
fn project_pair_publishes_pre_snapshot_and_zero_delta() {
    let fixture = Fixture::new();
    feed(&fixture.pre_runtime, SpectrumInputClock::LocalProject);
    feed(&fixture.post_runtime, SpectrumInputClock::LocalProject);
    assert!(fixture.serve_pre());
    assert_eq!(
        read_snapshot(&fixture.target.instance_dir)
            .unwrap()
            .clock_kind,
        SpectrumClockKind::ProjectTimeline
    );
    assert!(fixture.post.post_tick("post", Some(fixture.target.clone())));
    let view = fixture.post.try_view().unwrap();
    assert_eq!(view.status, SpectrumViewStatus::Active);
    let delta = view.difference.as_ref().unwrap();
    assert!(delta.raw_db.iter().all(|value| value.abs() < 1.0e-6));
    assert!(view.spectrum_timeline.frames().count() > 0);
}

fn assert_unavailable(fixture: &Fixture) {
    assert!(fixture.post.post_tick("post", Some(fixture.target.clone())));
    let view = fixture.post.try_view().unwrap();
    assert_eq!(view.status, SpectrumViewStatus::Unavailable);
    assert!(view.difference.is_none());
    assert_eq!(view.spectrum_timeline.frames().count(), 0);
    assert!(view.post_spectrum.is_some());
}

#[test]
fn mixed_clock_kinds_retire_delta_immediately_in_both_directions() {
    let fixture = Fixture::new();
    fixture.paired();
    feed(&fixture.pre_runtime, SpectrumInputClock::LocalProject);
    assert!(fixture.serve_pre());
    assert_unavailable(&fixture);
    // Returning to one kind at the same endpoint publishes a fresh pair, not the old lease.
    feed(&fixture.post_runtime, SpectrumInputClock::LocalProject);
    assert!(fixture.post.post_tick("post", Some(fixture.target.clone())));
    assert_eq!(
        fixture.post.try_view().unwrap().status,
        SpectrumViewStatus::Active
    );
    feed(&fixture.pre_runtime, SpectrumInputClock::LegacyPresentation);
    assert!(fixture.serve_pre());
    assert_unavailable(&fixture);
    feed(
        &fixture.post_runtime,
        SpectrumInputClock::LegacyPresentation,
    );
    assert!(fixture.post.post_tick("post", Some(fixture.target.clone())));
    assert_eq!(
        fixture.post.try_view().unwrap().status,
        SpectrumViewStatus::Active
    );
}

#[test]
fn project_pair_waits_for_both_complete_native_windows() {
    let fixture = Fixture::new();
    for runtime in [&fixture.pre_runtime, &fixture.post_runtime] {
        assert!(runtime.push_block_from_audio_with_clock(
            &[0.0; 512],
            2,
            Some(SpectrumInputClock::LocalProject(0))
        ));
    }
    assert!(fixture.serve_pre());
    assert!(read_snapshot(&fixture.target.instance_dir).is_none());
    assert!(fixture.post.post_tick("post", Some(fixture.target.clone())));
    assert!(fixture.post.try_view().unwrap().difference.is_none());
    feed_positioned(
        &fixture.pre_runtime,
        256,
        9_984,
        SpectrumInputClock::LocalProject,
        1.0,
    );
    assert!(fixture.serve_pre());
    assert!(read_snapshot(&fixture.target.instance_dir).is_some());
    assert!(fixture.post.post_tick("post", Some(fixture.target.clone())));
    assert!(fixture.post.try_view().unwrap().difference.is_none());
    feed_positioned(
        &fixture.post_runtime,
        256,
        9_984,
        SpectrumInputClock::LocalProject,
        1.0,
    );
    assert!(fixture.post.post_tick("post", Some(fixture.target.clone())));
    assert_eq!(
        fixture.post.try_view().unwrap().status,
        SpectrumViewStatus::Active
    );
}

#[test]
fn codec_preserves_each_clock_kind_and_rejects_untagged_or_unknown_publications() {
    let fixture = Fixture::new();
    fixture.paired();
    let snapshot = read_snapshot(&fixture.target.instance_dir).unwrap();
    for kind in [
        SpectrumClockKind::Presentation,
        SpectrumClockKind::ProjectTimeline,
    ] {
        let bytes = encode_snapshot(snapshot.request_id, kind, &snapshot.history);
        let decoded = decode_snapshot(&bytes).unwrap();
        assert_eq!(decoded.clock_kind, kind);
        assert_eq!(decoded.history, snapshot.history);
        for value in [0_u16, 3, u16::MAX] {
            let mut invalid = bytes.clone();
            invalid[26..28].copy_from_slice(&value.to_le_bytes());
            assert!(decode_snapshot(&invalid).is_none());
        }
        let mut old = bytes;
        old[..8].copy_from_slice(b"KHSPEC04");
        assert!(decode_snapshot(&old).is_none());
    }
}

#[test]
fn dropped_audio_does_not_retire_the_clock_or_the_existing_difference_field() {
    let fixture = Fixture::new();
    fixture.paired();
    let before = fixture.post.try_view().unwrap();
    let revision = fixture.post_runtime.spectrum_clock_revision();
    assert!(!fixture.post_runtime.push_block_from_audio_with_clock(
        &[],
        2,
        Some(SpectrumInputClock::LegacyPresentation(10240))
    ));
    assert_eq!(fixture.post_runtime.spectrum_clock_revision(), revision);
    assert!(fixture.post.post_tick("post", Some(fixture.target.clone())));
    let after = fixture.post.try_view().unwrap();
    assert_eq!(after.status, SpectrumViewStatus::Active);
    assert_eq!(after.difference, before.difference);
    assert_eq!(after.spectrum_timeline, before.spectrum_timeline);
}

#[test]
fn perceptual_view_reports_missing_output_latency_and_clears_on_reported_clock() {
    let fixture = Fixture::new();
    assert!(fixture
        .post_runtime
        .set_analysis_mode(AnalysisViewMode::Perceptual));
    for clock in [
        SpectrumInputClock::LocalProject(0),
        SpectrumInputClock::LocalRender(0),
    ] {
        fixture
            .post
            .store_view(SpectrumViewStatus::WarmingUp, None, None);
        assert!(!fixture.post_runtime.push_block_from_audio_with_clock(
            &[0.1; 512],
            2,
            Some(clock)
        ));
        let missing = fixture.post.try_view().unwrap();
        assert_eq!(missing.status, SpectrumViewStatus::OutputLatencyUnavailable);
        assert!(missing.perceptual_difference.is_none());
        assert!(missing.absolute_timeline.newest().is_none());
        assert!(fixture.post_runtime.push_block_from_audio_with_clock(
            &[0.1; 512],
            2,
            Some(SpectrumInputClock::LegacyPresentation(0))
        ));
        assert_ne!(
            fixture.post.try_view().unwrap().status,
            SpectrumViewStatus::OutputLatencyUnavailable
        );
    }
}

#[test]
fn absolute_view_publishes_local_timeline_and_psb_after_a_perceptual_latency_refusal() {
    for clock in [
        SpectrumInputClock::LocalProject,
        SpectrumInputClock::LocalRender,
    ] {
        let fixture = Fixture::new();
        assert!(fixture
            .post
            .set_post_analysis_mode(AnalysisViewMode::Perceptual));
        assert!(fixture.post.post_tick("post", Some(fixture.target.clone())));
        fixture
            .post
            .store_view(SpectrumViewStatus::WarmingUp, None, None);
        assert!(!fixture.post_runtime.push_block_from_audio_with_clock(
            &[0.1; 512],
            2,
            Some(clock(0))
        ));
        assert_eq!(
            fixture.post.try_view().unwrap().status,
            SpectrumViewStatus::OutputLatencyUnavailable
        );
        assert!(fixture
            .post
            .set_post_analysis_mode(AnalysisViewMode::Absolute));
        assert!(fixture.post.post_tick("post", None));
        assert_ne!(
            fixture.post.try_view().unwrap().status,
            SpectrumViewStatus::OutputLatencyUnavailable
        );
        for position in (0..9_600).step_by(256) {
            let count = 256.min(9_600 - position);
            let samples = (position..position + count)
                .flat_map(|index| {
                    let sample = (std::f32::consts::TAU * 1_000.0 * index as f32 / 48_000.0).sin();
                    [sample, sample]
                })
                .collect::<Vec<_>>();
            assert!(
                fixture.post_runtime.push_block_from_audio_with_clock(
                    &samples,
                    2,
                    Some(clock(position))
                ),
                "absolute input refused at {position}: {:?}",
                fixture.post_runtime.stats()
            );
            assert!(fixture
                .post_runtime
                .wait_for_input_for_test(Duration::from_secs(60)));
        }
        let history = fixture.post_runtime.try_absolute_history();
        assert!(
            history.is_some_and(|history| {
                history
                    .newest()
                    .is_some_and(|frame| frame.presentation_end_samples == 9_600)
            }),
            "absolute worker must publish fresh local facts after completing the real input"
        );
        assert!(fixture.post.post_tick("post", None));
        let view = fixture.post.try_view().unwrap();
        assert_eq!(view.status, SpectrumViewStatus::Active);
        assert_eq!(view.analysis_mode, AnalysisViewMode::Absolute);
        let frame = view.absolute_timeline.newest().unwrap();
        assert_eq!(frame.presentation_end_samples, 9_600);
        assert!(frame.is_valid() && frame.psb.is_some());
        assert!(view.perceptual_difference.is_none());
        assert!(!fixture.post_runtime.presentation_clock_aligned());
    }
}

#[test]
fn worker_waits_for_selected_pair_endpoint_after_generation_cut() {
    let temp = tempfile::tempdir().unwrap();
    let target = |id: &str| {
        let path = temp.path().join(id).join("pre.json");
        crate::atomic_file::write_bytes_atomic(&path, b"{}").unwrap();
        SpectrumTarget::from_pre_json(id.into(), &path).unwrap()
    };
    let a = target("pre_a");
    let b = target("pre_b");
    let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    let post = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
    post.set_pair_authority_revision(4);
    post.set_post_visible(true);
    post.service_post_endpoint("post", Some(a.clone()), "Fixture");
    let old = post
        .post_session
        .lock()
        .unwrap()
        .as_ref()
        .unwrap()
        .request_id;

    post.set_pair_authority_revision(5);
    let tick = post.request_exchange_tick_for_test().expect("live worker");
    assert!(post.wait_exchange_tick_for_test(tick, Duration::from_secs(2)));
    let stale = post.post_session.lock().unwrap().as_ref().unwrap().clone();
    assert_eq!(
        stale.authority_revision, 4,
        "old endpoint must not carry generation 5"
    );
    assert_eq!(stale.request_id, old);

    post.service_post_endpoint("post", Some(b.clone()), "Fixture");
    let tick = post.request_exchange_tick_for_test().expect("live worker");
    assert!(post.wait_exchange_tick_for_test(tick, Duration::from_secs(2)));
    let current = post.post_session.lock().unwrap().as_ref().unwrap().clone();
    assert_eq!(current.target, Some(b));
    assert_eq!(current.authority_revision, 5);
    assert_ne!(current.request_id, old);
    post.shutdown();
    runtime.shutdown_and_join();
}

#[test]
fn first_paired_freq_pcm_keeps_warmup_across_clock_revision() {
    assert_first_paired_freq_pcm_orders(false);
}

#[test]
fn first_pcm_between_clock_and_history_keeps_warmup() {
    assert_first_paired_freq_pcm_orders(true);
}

fn assert_first_paired_freq_pcm_orders(before_history: bool) {
    use crate::spectrum_runtime::SpectrumInputClock;
    for input in [
        SpectrumInputClock::VerifiedVst3 {
            start_samples: 0,
            proof_revision: 1,
        },
        SpectrumInputClock::VerifiedAudioUnit {
            start_samples: 0,
            proof_revision: 1,
        },
        SpectrumInputClock::LocalProject(0),
    ] {
        for dropped in [false, true] {
            let temp = tempfile::tempdir().unwrap();
            let pre_json = temp.path().join("pre.json");
            crate::atomic_file::write_bytes_atomic(&pre_json, b"{}").unwrap();
            let target = SpectrumTarget::from_pre_json("pre".into(), &pre_json).unwrap();
            let runtime =
                SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
            let post = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
            let clock = crate::spectrum_exchange::clock::TestClock::new();
            post.use_test_clock(&clock);
            post.set_post_visible(true);
            assert!(post.post_tick("post", Some(target.clone())));
            let session = post.post_session.lock().unwrap().as_ref().unwrap().clone();
            let before = runtime.spectrum_clock_revision();
            clock.advance(Duration::from_millis(1));
            let inject = || {
                assert!(runtime.push_block_from_audio_with_clock(&[0.15; 512], 2, Some(input)));
                assert!(runtime.spectrum_clock_was_observed());
                assert_ne!(runtime.spectrum_clock_revision(), before);
                if dropped {
                    runtime.note_analysis_clock_drop_from_audio();
                    assert!(runtime.spectrum_clock_kind().is_none());
                }
            };
            if before_history {
                let _ = post.join_post_view_with_read_boundaries(
                    &session,
                    &target,
                    post.clock_now(),
                    inject,
                    || {},
                );
            } else {
                let _ = post.join_post_view_after_read(&session, &target, post.clock_now(), inject);
            }
            let view = post.try_view().unwrap();
            let expected = if dropped {
                SpectrumViewStatus::Unavailable
            } else {
                SpectrumViewStatus::WarmingUp
            };
            assert_eq!(view.status, expected, "{input:?}, dropped={dropped}");
            assert!(view.difference.is_none() && view.post_spectrum.is_none());
            post.shutdown();
            runtime.shutdown_and_join();
        }
    }
}

#[test]
fn pair_only_cut_keeps_fresh_post_trace_but_not_previous_delta() {
    let fixture = Fixture::new();
    fixture.paired();
    let before = fixture.post.try_view().unwrap();
    let token = fixture.post_runtime.analysis_clock_token();
    assert_eq!(before.status, SpectrumViewStatus::Active);
    assert!(before.difference.is_some() && before.post_spectrum.is_some());

    fixture.post.set_pair_authority_revision(5);
    let after = fixture.post.try_view().unwrap();
    assert_eq!(fixture.post_runtime.analysis_clock_token(), token);
    assert_eq!(after.status, SpectrumViewStatus::WarmingUp);
    assert!(after.difference.is_none());
    assert_eq!(after.spectrum_timeline.frames().count(), 0);
    assert_eq!(after.post_spectrum, before.post_spectrum);
    assert_eq!(after.post_spectrum_history, before.post_spectrum_history);

    let written = after.post_spectrum_history.local_written_at().unwrap();
    let until = (written + PRESENTATION_HOLD).saturating_duration_since(fixture.post.clock_now());
    let steps = u64::try_from(until.as_nanos().div_ceil(1_000_000)).unwrap();
    assert!(steps > 0);
    fixture.clock.advance(Duration::from_millis(steps - 1));
    assert!(fixture.post.try_view().unwrap().post_spectrum.is_some());
    fixture.clock.advance(Duration::from_millis(1));
    let expired = fixture.post.try_view().unwrap();
    assert!(expired.post_spectrum.is_none() && expired.difference.is_none());
    assert_eq!(expired.post_spectrum_history.frames().count(), 0);
    assert_eq!(expired.spectrum_timeline.frames().count(), 0);
    // A repeated ordinary UI read at the same exact injected deadline must not
    // advance the lease or borrow the pre-cut presentation.
    let repeated = fixture.post.try_view().unwrap();
    assert!(repeated.post_spectrum.is_none() && repeated.difference.is_none());
    assert_eq!(repeated.post_spectrum_history.frames().count(), 0);
    assert_eq!(repeated.spectrum_timeline.frames().count(), 0);
}

#[test]
fn explicit_clock_loss_clears_still_fresh_unavailable_post_trace() {
    let fixture = Fixture::new();
    fixture.paired();
    feed(&fixture.pre_runtime, SpectrumInputClock::LocalProject);
    assert!(fixture.serve_pre());
    assert_unavailable(&fixture);
    let fresh = fixture.post.try_view().unwrap();
    let written = fresh.post_spectrum_history.local_written_at().unwrap();
    assert!(fixture.post.clock_now().saturating_duration_since(written) < PRESENTATION_HOLD);
    fixture.post_runtime.note_analysis_clock_drop_from_audio();
    let after_loss = fixture.post.try_view().unwrap();
    assert!(after_loss.post_spectrum.is_none() && after_loss.difference.is_none());
    assert_eq!(after_loss.post_spectrum_history.frames().count(), 0);
}

#[test]
fn mid_side_round_trip_retires_paired_request_before_next_exchange_tick() {
    let fixture = Fixture::new();
    fixture.paired();
    let snapshot = || {
        fixture
            .post
            .post_session
            .lock()
            .unwrap()
            .as_ref()
            .unwrap()
            .clone()
    };
    let old = snapshot();
    assert!(fixture.post.try_view().unwrap().difference.is_some());

    assert!(fixture.post.set_post_mid_side_enabled(true));
    let mid_side = snapshot();
    assert_ne!(mid_side.request_id, old.request_id);
    assert!(mid_side.state_epoch_samples.is_none());
    assert!(fixture.post.set_post_mid_side_enabled(true));
    assert_eq!(snapshot().request_id, mid_side.request_id);
    assert!(!fixture.post.join_post_view_after_read(
        &mid_side,
        &fixture.target,
        fixture.post.clock_now(),
        || {}
    ));

    assert!(fixture.post.set_post_mid_side_enabled(false));
    let back = snapshot();
    assert_ne!(back.request_id, mid_side.request_id);
    assert_ne!(back.request_id, old.request_id);
    assert!(!fixture.post.join_post_view_after_read(
        &old,
        &fixture.target,
        fixture.post.clock_now(),
        || {}
    ));
    assert!(fixture.post.try_view().unwrap().difference.is_none());

    fixture.renew_request();
    assert!(fixture.pre.pre_tick("pre", &fixture.target.instance_dir));
    for runtime in [&fixture.pre_runtime, &fixture.post_runtime] {
        feed_positioned(
            runtime,
            10_240,
            10_240,
            SpectrumInputClock::LegacyPresentation,
            1.0,
        );
    }
    assert!(fixture.serve_pre());
    assert!(fixture.post.post_tick("post", Some(fixture.target.clone())));
    let restored = fixture.post.try_view().unwrap();
    assert_eq!(restored.status, SpectrumViewStatus::Active);
    assert!(restored.difference.unwrap().presentation_end_samples > 10_240);
}

#[path = "spectrum_exchange_absolute_run_tests.rs"]
mod absolute_run;
