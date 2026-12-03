use super::*;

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
