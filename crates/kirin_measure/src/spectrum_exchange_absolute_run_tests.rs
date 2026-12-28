use super::*;

fn absolute() -> Fixture {
    let f = Fixture::new();
    assert!(f.post.set_post_analysis_mode(AnalysisViewMode::Absolute));
    assert!(f.post.post_tick("post", None));
    f
}

fn input(f: &Fixture, start: i64, size: usize) {
    let pcm: Vec<_> = (start..start + size as i64)
        .flat_map(|i| {
            let v = (std::f32::consts::TAU * i as f32 / 48.0).sin();
            [v, v]
        })
        .collect();
    assert!(f.post_runtime.push_block_from_audio_with_clock(
        &pcm,
        2,
        Some(SpectrumInputClock::LocalProject(start)),
    ));
    assert!(f
        .post_runtime
        .wait_for_input_for_test(Duration::from_secs(30)));
}

fn poll(f: &Fixture) -> crate::AbsoluteTimeline {
    assert!(f.post.post_tick("post", None));
    f.post.try_view().unwrap().absolute_timeline
}

#[test]
fn completed_aperture_reaches_mid_lap_poll_once() {
    let f = absolute();
    let mut prior = 0;
    for lap in 0..5 {
        for block in 0..75 {
            input(&f, block * 64, 64);
            // The first callback boundary at or after 50 ms.
            if block == 37 && lap > 0 {
                let value = poll(&f);
                assert_eq!(value.run_id, prior);
                let frame = value.newest().expect("completed aperture before wrap");
                assert_eq!(frame.presentation_end_samples, 4_800);
                assert!(frame.sharpness.is_some() && frame.psb.is_some());
                let (at, waiting) = value.handoff.unwrap();
                assert!(at <= std::time::Instant::now());
                let empty = poll(&f);
                assert_eq!(waiting, empty.run_id);
                assert!(empty.newest().is_none());
                assert_ne!(empty.run_id, 0);
                assert_ne!(empty.run_id, prior);
            }
        }
        let current = f.post_runtime.try_absolute_history().unwrap();
        assert_eq!(current.frames().len(), 1);
        prior = current.run_id;
    }
    assert_eq!(poll(&f).run_id, prior);
    input(&f, 0, 64);
    assert!(poll(&f).newest().is_none(), "already delivered before wrap");
}

#[test]
fn missing_first_clock_publishes_a_new_empty_run_every_lap() {
    let f = absolute();
    for start in (0..9_600).step_by(256) {
        input(&f, start, (9_600 - start).min(256) as usize);
    }
    let initial = poll(&f);
    assert!(initial.newest().is_some());
    let mut prior = initial.run_id;
    for _ in 0..12 {
        assert!(!f
            .post_runtime
            .push_block_from_audio_with_clock(&[0.1; 512], 2, None));
        for start in (256..3_840).step_by(256) {
            input(&f, start, 256);
        }
        let empty = poll(&f);
        assert!(empty.newest().is_none());
        assert_ne!(empty.run_id, 0);
        assert_ne!(empty.run_id, prior);
        prior = empty.run_id;
    }
}

#[test]
fn newest_completion_survives_a_failed_publication_but_not_expiry() {
    let f = absolute();
    for _ in 0..2 {
        for block in 0..75 {
            input(&f, block * 64, 64);
        }
    }
    let expected = f.post_runtime.try_absolute_history().unwrap().run_id;
    input(&f, 0, 64);
    let waiting = f.post_runtime.try_absolute_history().unwrap().run_id;
    let mut failed_at = None;
    assert!(!f
        .post_runtime
        .publish_absolute_history(f.post.clock_now(), |value| {
            failed_at = value.handoff;
            false
        }));
    let value = poll(&f);
    assert_eq!(value.run_id, expected);
    assert_eq!(value.handoff, failed_at);
    let (at, run) = value.handoff.unwrap();
    assert_eq!(run, waiting);
    f.clock
        .advance(at.duration_since(f.post.clock_now()) + Duration::from_millis(701));
    let stale = f.post.try_view().unwrap();
    assert_eq!(stale.status, SpectrumViewStatus::WarmingUp);
    assert_eq!(stale.absolute_timeline.run_id, waiting);
    assert!(stale.absolute_timeline.newest().is_none());
}

#[test]
fn missing_clock_revokes_an_unread_completion() {
    let f = absolute();
    for block in 0..75 {
        input(&f, block * 64, 64);
    }
    input(&f, 0, 64);
    assert!(!f
        .post_runtime
        .push_block_from_audio_with_clock(&[0.1; 512], 2, None));
    input(&f, 256, 256);
    let value = poll(&f);
    assert_ne!(value.run_id, 0);
    assert!(value.newest().is_none());
}
