use super::*;
use crate::spectrum_runtime::SpectrumInputClock;

struct Fixture {
    _temp: tempfile::TempDir,
    target: SpectrumTarget,
    post: Arc<SpectrumCoordinator>,
    runtime: Arc<SpectrumRuntime>,
    clock: Arc<super::super::clock::TestClock>,
    request: Uuid,
}

impl Fixture {
    fn new() -> Self {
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
        let request = post
            .post_session
            .lock()
            .unwrap()
            .as_ref()
            .unwrap()
            .request_id;
        let mut history = crate::PerceptualHistory::with_capacity();
        history.push(crate::PerceptualFrame {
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
                request,
                &history,
                SpectrumClockKind::Presentation,
            ),
        )
        .unwrap();
        assert_eq!(
            read_perceptual_snapshot(temp.path()).unwrap().request_id,
            request
        );
        runtime.note_analysis_clock_drop_from_audio();
        assert_eq!(runtime.spectrum_clock_kind(), None);
        Self {
            _temp: temp,
            target,
            post,
            runtime,
            clock,
            request,
        }
    }

    fn current_request(&self) -> Uuid {
        self.post
            .post_session
            .lock()
            .unwrap()
            .as_ref()
            .unwrap()
            .request_id
    }

    fn tick(&self, d: Duration, expected: SpectrumViewStatus) {
        self.clock.advance(d);
        assert!(self.post.post_tick("post", Some(self.target.clone())));
        let view = self.post.try_view().unwrap();
        assert_eq!(view.status, expected);
        assert!(view.perceptual_difference.is_none());
        assert!(view.perceptual_timeline.newest().is_none());
    }
}
impl Drop for Fixture {
    fn drop(&mut self) {
        self.post.shutdown();
        self.runtime.shutdown_and_join();
    }
}

#[test]
fn exact_pre_and_unobserved_post_drop_to_unavailable_at_the_two_second_display_limit() {
    let f = Fixture::new();
    f.tick(Duration::ZERO, SpectrumViewStatus::WarmingUp);
    for _ in 0..3 {
        f.tick(REQUEST_RENEW_INTERVAL, SpectrumViewStatus::WarmingUp);
    }
    f.tick(Duration::from_millis(499), SpectrumViewStatus::WarmingUp);
    f.tick(Duration::from_millis(1), SpectrumViewStatus::Unavailable);
    f.tick(Duration::from_millis(500), SpectrumViewStatus::Unavailable);
    assert_eq!(f.current_request(), f.request);
    assert!(f.runtime.perceptual_rearm_pending());
}

#[test]
fn first_clock_after_the_display_limit_classifies_the_same_request_before_rearm() {
    for compatible in [true, false] {
        let f = Fixture::new();
        f.tick(Duration::ZERO, SpectrumViewStatus::WarmingUp);
        for _ in 0..3 {
            f.tick(REQUEST_RENEW_INTERVAL, SpectrumViewStatus::WarmingUp);
        }
        f.tick(REQUEST_RENEW_INTERVAL, SpectrumViewStatus::Unavailable);
        assert_eq!(f.current_request(), f.request);
        let clock = if compatible {
            SpectrumInputClock::LegacyPresentation(4_800)
        } else {
            SpectrumInputClock::VerifiedAax {
                start_samples: 4_800,
                proof_revision: 1,
            }
        };
        assert!(f
            .runtime
            .push_block_from_audio_with_clock(&[0.15; 512], 2, Some(clock)));
        assert!(f.runtime.wait_for_input_for_test(Duration::from_secs(5)));
        let expected = if compatible {
            SpectrumViewStatus::WarmingUp
        } else {
            SpectrumViewStatus::Unavailable
        };
        f.tick(Duration::ZERO, expected);
        let after = f.current_request();
        assert_eq!(after != f.request, compatible);
        assert_eq!(f.runtime.perceptual_rearm_pending(), !compatible);
        f.tick(Duration::ZERO, expected);
        assert_eq!(f.current_request(), after);
    }
}

#[test]
fn a_pre_that_never_answers_stops_saying_preparing() {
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
    let status = |advance: Duration| {
        clock.advance(advance);
        post.post_tick("post", Some(target.clone()));
        post.try_view().unwrap().status
    };
    assert_eq!(status(Duration::ZERO), SpectrumViewStatus::WarmingUp);
    assert_eq!(
        status(Duration::from_millis(1_999)),
        SpectrumViewStatus::WarmingUp
    );
    assert_eq!(
        status(Duration::from_millis(1)),
        SpectrumViewStatus::Unavailable
    );
    // The session stays open and keeps asking; the view does not fall back to "preparing".
    assert_eq!(
        status(Duration::from_secs(30)),
        SpectrumViewStatus::Unavailable
    );
    assert!(post.post_session.lock().unwrap().is_some());
    post.shutdown();
    runtime.shutdown_and_join();
}
