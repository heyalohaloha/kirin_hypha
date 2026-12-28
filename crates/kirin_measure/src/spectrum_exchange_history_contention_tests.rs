use super::*;

#[test]
fn au_post_publication_finishing_during_pre_read_keeps_the_exact_series() {
    let fixture = Fixture::new();
    let clock = |start_samples| SpectrumInputClock::VerifiedAudioUnit {
        start_samples,
        proof_revision: 1,
    };
    let post = &fixture.post;
    let runtime = &fixture.post_runtime;
    feed(&fixture.pre_runtime, clock);
    feed(runtime, clock);
    assert!(fixture.serve_pre());
    assert!(post.post_tick("post", Some(fixture.target.clone())));
    let before = post.try_view().unwrap();
    let end = before.difference.unwrap().presentation_end_samples;
    let series = before.spectrum_timeline.continuity();
    assert_ne!(series, 0);

    // Only the first local read is busy. PRE and POST have actually advanced.
    feed_positioned(&fixture.pre_runtime, 10_240, 2_048, clock, 1.0);
    feed_positioned(runtime, 10_240, 2_048, clock, 1.0);
    assert!(fixture.serve_pre());
    let session = post.post_session.lock().unwrap().as_ref().unwrap().clone();
    let release = runtime.hold_spectrum_history_for_test();
    assert!(post.join_post_view_after_read(&session, &fixture.target, post.clock_now(), release));
    let next = post.try_view().unwrap();
    assert_eq!(next.status, SpectrumViewStatus::Active);
    assert!(next.difference.unwrap().presentation_end_samples > end);
    assert_eq!(next.spectrum_timeline.continuity(), series);
    assert_eq!(
        next.post_spectrum_history.continuity(),
        before.post_spectrum_history.continuity()
    );

    // A real clock loss in the same interval must still withdraw the delta.
    let release = runtime.hold_spectrum_history_for_test();
    post.join_post_view_after_read(&session, &fixture.target, post.clock_now(), || {
        release();
        runtime.note_analysis_clock_drop_from_audio();
    });
    assert!(post.try_view().unwrap().difference.is_none());
}

#[test]
fn local_render_freq_holds_only_current_post_during_history_contention() {
    for channels in [1, 2] {
        let fixture = Fixture::with_layout(if channels == 1 {
            crate::channel_layout::ChannelLayout::mono()
        } else {
            crate::channel_layout::ChannelLayout::stereo()
        });
        let runtime = &fixture.post_runtime;
        feed(&fixture.pre_runtime, |p| {
            SpectrumInputClock::VerifiedAudioUnit {
                start_samples: p,
                proof_revision: 1,
            }
        });
        feed(runtime, SpectrumInputClock::LocalRender);
        assert!(fixture.serve_pre());
        assert!(fixture.post.post_tick("post", Some(fixture.target.clone())));
        let view = fixture.post.try_view().unwrap();
        assert!(view.difference.is_none());
        let prev = view.post_spectrum.expect("POST local-render frame");
        assert_eq!(prev.channels, channels as u8);
        let session = fixture
            .post
            .post_session
            .lock()
            .unwrap()
            .as_ref()
            .unwrap()
            .clone();
        // LocalRender is intentionally not authority for a common PRE/POST timeline.
        assert!(runtime.spectrum_clock_kind().is_none());
        runtime.while_watch_spectrum_busy_for_test(|| {
            assert!(fixture.post.join_post_view_after_read(
                &session,
                &fixture.target,
                Instant::now(),
                || {},
            ));
            let view = fixture.post.try_view().unwrap();
            assert!(view.difference.is_none());
            assert_eq!(view.status, SpectrumViewStatus::WarmingUp);
            assert!(!runtime.spectrum_clock_was_observed());
            assert_eq!(
                view.post_spectrum
                    .as_ref()
                    .map(|f| f.presentation_end_samples),
                Some(prev.presentation_end_samples),
            );
        });
        feed(runtime, |p| SpectrumInputClock::LocalRender(p + 10_240));
        assert!(fixture.post.post_tick("post", Some(fixture.target.clone())));
        let next = fixture.post.try_view().unwrap();
        assert!(next.difference.is_none());
        assert!(
            next.post_spectrum.unwrap().presentation_end_samples > prev.presentation_end_samples
        );
        let session = fixture
            .post
            .post_session
            .lock()
            .unwrap()
            .as_ref()
            .unwrap()
            .clone();
        runtime.while_watch_spectrum_busy_for_test(|| {
            assert!(fixture.post.join_post_view_after_read(
                &session,
                &fixture.target,
                Instant::now() + PRESENTATION_HOLD,
                || {},
            ));
            assert!(fixture.post.try_view().unwrap().post_spectrum.is_none());
        });
    }
}

#[test]
fn common_clock_to_local_render_keeps_only_fresh_post_then_rejoins() {
    for channels in [1, 2] {
        for is_au in [true, false] {
            let fixture = Fixture::with_layout(if channels == 1 {
                crate::channel_layout::ChannelLayout::mono()
            } else {
                crate::channel_layout::ChannelLayout::stereo()
            });
            let shared = |start_samples| {
                if is_au {
                    SpectrumInputClock::VerifiedAudioUnit {
                        start_samples,
                        proof_revision: 1,
                    }
                } else {
                    SpectrumInputClock::VerifiedVst3 {
                        start_samples,
                        proof_revision: 1,
                    }
                }
            };
            let post = &fixture.post;
            let runtime = &fixture.post_runtime;
            feed(&fixture.pre_runtime, shared);
            feed(runtime, shared);
            assert!(fixture.serve_pre());
            assert!(post.post_tick("post", Some(fixture.target.clone())));
            let active = post.try_view().unwrap();
            let before = active
                .difference
                .expect("common Delta")
                .presentation_end_samples;
            assert_eq!(active.status, SpectrumViewStatus::Active);

            // Fresh POST-only audio has actually been processed on a local
            // render coordinate while PRE still has the old common fact.
            feed_positioned(
                runtime,
                10_240,
                10_240,
                SpectrumInputClock::LocalRender,
                0.4,
            );
            assert!(post.post_tick("post", Some(fixture.target.clone())));
            let local = post.try_view().unwrap();
            let local_frame = local.post_spectrum.expect("fresh independent POST");
            let current_frame = runtime.try_history().unwrap().newest().unwrap().clone();
            assert_eq!(
                local_frame.presentation_end_samples,
                current_frame.presentation_end_samples
            );
            assert_eq!(local_frame.generation, current_frame.generation);
            assert!(local_frame.presentation_end_samples > before);
            assert_eq!(local_frame.channels, channels as u8);
            assert!(local.difference.is_none());
            assert_ne!(local.status, SpectrumViewStatus::Active);

            let session = post.post_session.lock().unwrap().as_ref().unwrap().clone();
            let wrote = post
                .try_view()
                .unwrap()
                .post_spectrum_history
                .local_written_at()
                .unwrap();
            runtime.while_watch_spectrum_busy_for_test(|| {
                assert!(post.join_post_view_after_read(&session, &fixture.target, wrote, || {}));
                let during = post.try_view().unwrap();
                assert_eq!(during.post_spectrum.as_ref(), Some(&local_frame));
                assert!(during.difference.is_none());
                assert_eq!(during.post_spectrum_history.local_written_at(), Some(wrote));
                let just_before = wrote + PRESENTATION_HOLD - Duration::from_millis(1);
                for _ in 0..2 {
                    assert!(post.join_post_view_after_read(
                        &session,
                        &fixture.target,
                        just_before,
                        || {}
                    ));
                    let held = post.try_view().unwrap();
                    assert_eq!(held.post_spectrum.as_ref(), Some(&local_frame));
                    assert_eq!(held.post_spectrum_history.local_written_at(), Some(wrote));
                    assert!(held.difference.is_none());
                }
                for tick in [
                    wrote + PRESENTATION_HOLD,
                    wrote + PRESENTATION_HOLD + Duration::from_millis(1),
                ] {
                    post.join_post_view_after_read(&session, &fixture.target, tick, || {});
                    let expired = post.try_view().unwrap();
                    assert!(expired.post_spectrum.is_none() && expired.difference.is_none());
                }
            });

            // Both producers must provide fresh common evidence again.
            let _ = fixture.serve_pre();
            let mut recovered = None;
            for start in [20_480, 30_720, 40_960] {
                feed_positioned(&fixture.pre_runtime, start, 10_240, shared, 1.0);
                feed_positioned(runtime, start, 10_240, shared, 0.4);
                let _ = fixture.serve_pre();
                post.post_tick("post", Some(fixture.target.clone()));
                if let Some(difference) = post.try_view().unwrap().difference {
                    recovered = Some(difference.presentation_end_samples);
                    break;
                }
            }
            assert!(recovered.is_some_and(|end| end > local_frame.presentation_end_samples));
        }
    }
}
