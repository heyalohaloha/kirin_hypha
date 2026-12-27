use super::*;
use crate::spectrum_runtime::SpectrumInputClock;

#[test]
fn exact_pre_waits_for_the_first_post_clock_then_classifies_that_tick() {
    for compatible in [true, false] {
        let temp = tempfile::tempdir().unwrap();
        let pre_json = temp.path().join("pre.json");
        crate::atomic_file::write_bytes_atomic(&pre_json, b"{}").unwrap();
        let target = SpectrumTarget::from_pre_json("pre".into(), &pre_json).unwrap();
        let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
        let post = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
        let clock = super::super::clock::TestClock::new();
        post.use_test_clock(&clock);
        assert!(post.set_post_analysis_mode(AnalysisViewMode::Perceptual));
        post.set_post_visible(true);
        assert!(post.post_tick("post", Some(target.clone())));
        let current_request = || {
            post.post_session
                .lock()
                .unwrap()
                .as_ref()
                .unwrap()
                .request_id
        };
        let before = current_request();

        let mut remote = crate::PerceptualHistory::with_capacity();
        remote.push(crate::PerceptualFrame {
            schema_version: crate::PERCEPTUAL_SCHEMA_VERSION,
            sample_rate: 48_000,
            aperture_samples: 4_800,
            presentation_end_samples: 4_800,
            state_epoch_samples: 0,
            generation: 1,
            channel_mode: SpectrumChannelMode::Lr,
            channels: 2,
            sharpness: 1.0,
            psb: None,
        });
        write_perceptual_snapshot(
            temp.path(),
            &encode_perceptual_snapshot_with_clock(
                before,
                &remote,
                SpectrumClockKind::Presentation,
            ),
        )
        .unwrap();
        assert_eq!(
            read_perceptual_snapshot(temp.path()).unwrap().request_id,
            before
        );
        assert_eq!(runtime.spectrum_clock_kind(), None);
        // A documented zero legacy definition comes from actual PCM ingress,
        // not from constructing or enabling a runtime. Lose the observation
        // through the same explicit call used by guarded host ingest.
        assert!(runtime.push_block_from_audio_with_clock(
            &[0.15; 512],
            2,
            Some(SpectrumInputClock::LegacyPresentation(4_544)),
        ));
        assert!(runtime.wait_for_input_for_test(Duration::from_secs(5)));
        assert_eq!(
            runtime.spectrum_clock_kind(),
            Some(SpectrumClockKind::Presentation)
        );
        runtime.note_analysis_clock_drop_from_audio();
        assert_eq!(runtime.spectrum_clock_kind(), None);
        for _ in 0..2 {
            assert!(post.post_tick("post", Some(target.clone())));
            let view = post.try_view().unwrap();
            assert_eq!(view.status, SpectrumViewStatus::WarmingUp);
            assert!(view.perceptual_difference.is_none());
            assert!(runtime.perceptual_rearm_pending());
            assert_eq!(current_request(), before);
        }

        let appeared = if compatible {
            SpectrumInputClock::LegacyPresentation(4_800)
        } else {
            SpectrumInputClock::VerifiedAax {
                start_samples: 4_800,
                proof_revision: 1,
            }
        };
        assert!(runtime.push_block_from_audio_with_clock(&[0.15; 512], 2, Some(appeared)));
        assert!(runtime.wait_for_input_for_test(Duration::from_secs(5)));
        assert_eq!(
            runtime.spectrum_clock_kind(),
            Some(if compatible {
                SpectrumClockKind::Presentation
            } else {
                SpectrumClockKind::AaxEngine
            })
        );
        // Exactly one POST tick after the independently observed clock, not a retry loop.
        assert!(post.post_tick("post", Some(target.clone())));
        let returned = post.try_view().unwrap();
        assert!(returned.perceptual_difference.is_none());
        assert_eq!(
            returned.status,
            if compatible {
                SpectrumViewStatus::WarmingUp
            } else {
                SpectrumViewStatus::Unavailable
            }
        );
        let after = current_request();
        assert_eq!(after != before, compatible);
        assert_eq!(runtime.perceptual_rearm_pending(), !compatible);
        assert!(post.post_tick("post", Some(target)));
        assert_eq!(current_request(), after, "a second tick cannot rearm twice");
        assert!(post.try_view().unwrap().perceptual_difference.is_none());
        post.shutdown();
        runtime.shutdown_and_join();
    }
}

#[test]
fn unobserved_clock_and_legacy_zero_are_distinct_without_changing_generation_on_first_input() {
    let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    assert!(runtime.set_enabled(true));
    assert_eq!(runtime.spectrum_clock_kind(), None);
    assert_eq!(runtime.latest_presentation_end(), None);
    let initial = runtime.analysis_clock_token();
    assert!(runtime.push_block_from_audio(&[0.0; 512], 2, Some(0)));
    assert!(runtime.wait_for_input_for_test(Duration::from_secs(5)));
    assert_eq!(runtime.analysis_clock_token(), initial);
    assert_eq!(runtime.latest_presentation_end(), Some(256));
    assert_eq!(
        runtime.spectrum_clock_kind(),
        Some(SpectrumClockKind::Presentation)
    );

    // A packet drop without explicit host-clock revocation may still know
    // its coordinate kind; no fabricated endpoint is introduced.
    assert!(!runtime.push_block_from_audio(&[0.0; 512], 2, None));
    assert_eq!(
        runtime.spectrum_clock_kind(),
        Some(SpectrumClockKind::Presentation)
    );
    runtime.note_analysis_clock_drop_from_audio();
    assert_eq!(runtime.latest_presentation_end(), None);
    assert_eq!(runtime.spectrum_clock_kind(), None);
    assert!(runtime.push_block_from_audio(&[0.0; 512], 2, Some(256)));
    assert!(runtime.wait_for_input_for_test(Duration::from_secs(5)));
    assert_eq!(
        runtime.spectrum_clock_kind(),
        Some(SpectrumClockKind::Presentation)
    );
    runtime.shutdown_and_join();
}

#[test]
fn history_readers_cannot_infer_an_observation_from_an_empty_snapshot() {
    use crate::spectrum_runtime::SpectrumHistoryRead;

    let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    assert!(runtime.set_enabled(true));
    let assert_readers = |expected| {
        assert_eq!(runtime.spectrum_clock_kind(), expected);
        assert!(matches!(
            runtime.read_history_for_exchange(),
            SpectrumHistoryRead::Ready { clock, history, .. }
                if clock == expected && history.newest().is_none()
        ));
        let (freq, clock) = runtime.try_history_with_clock().unwrap();
        assert!(freq.newest().is_none());
        assert_eq!(clock, expected);
        assert_eq!(
            runtime.try_history_with_alignment().unwrap().1,
            expected == Some(SpectrumClockKind::Presentation)
        );
        assert_eq!(
            runtime
                .try_perceptual_history_with_clock()
                .map(|(history, clock)| {
                    assert!(history.newest().is_none());
                    clock
                }),
            expected
        );
    };
    assert_readers(None);
    runtime.observe_legacy_presentation_for_test();
    assert_readers(Some(SpectrumClockKind::Presentation));
    runtime.note_analysis_clock_drop_from_audio();
    assert_readers(None);
    assert!(runtime.push_block_from_audio(&[0.0; 512], 2, Some(256)));
    assert!(runtime.wait_for_input_for_test(Duration::from_secs(5)));
    assert_readers(Some(SpectrumClockKind::Presentation));
    runtime.shutdown_and_join();
}
