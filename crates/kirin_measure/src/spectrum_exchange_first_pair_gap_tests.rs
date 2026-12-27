// H396: project Rust facts to the unchanged FREQ painter's precedence in a fixture only.
use super::*;

fn paired_label(status: SpectrumViewStatus, flags: [bool; 6]) -> &'static str {
    let [active, snapshot, low, au_cycle, explicit_notice, active_waiting] = flags;
    if explicit_notice {
        return "EXPLICIT COMPARISON NOTICE";
    }
    if !active {
        return "INACTIVE";
    }
    if au_cycle && !(status == SpectrumViewStatus::Active && active_waiting) {
        // Ordinary FREQ hands the AU-cycle reason through for these statuses.
        return "Restart playback once to compare";
    }
    if !snapshot
        || status == SpectrumViewStatus::WarmingUp
        || (status == SpectrumViewStatus::Active && active_waiting)
    {
        return if low {
            "LOW NEEDS 0.4 SEC OF UNBROKEN AUDIO"
        } else {
            "PREPARING ANALYSIS"
        };
    }
    if status == SpectrumViewStatus::Active {
        "PAIRED DATA BRANCH"
    } else {
        "CANNOT COMPARE — CHECK PRE IS ON, THEN PLAY AGAIN"
    }
}

#[test]
fn first_pair_focus_and_painter_projection_covers_w2_h396() {
    use SpectrumViewStatus::{Active as A, Unavailable as U, WarmingUp as W};
    let start = Instant::now();
    let wait = "PREPARING ANALYSIS";
    let none = "CANNOT COMPARE — CHECK PRE IS ON, THEN PLAY AGAIN";
    let low = "LOW NEEDS 0.4 SEC OF UNBROKEN AUDIO";
    let cycle = "Restart playback once to compare";
    // Flags: active / snapshot / LOW / AU Cycle / notice / waiting-to-resume.
    let matrix = [
        (
            "cold_silent",
            None,
            0,
            false,
            false,
            U,
            [false, true, false, false, false, false],
            "INACTIVE",
        ),
        (
            "first_sound_no_clock",
            None,
            0,
            false,
            false,
            U,
            [true, true, false, false, false, false],
            wait,
        ),
        (
            "first_sound_no_snapshot",
            None,
            0,
            false,
            false,
            U,
            [true, false, false, false, false, false],
            wait,
        ),
        (
            "first_sound_no_pre_clock",
            None,
            0,
            false,
            false,
            U,
            [true, true, false, false, false, false],
            wait,
        ),
        (
            "low_short",
            None,
            0,
            false,
            false,
            W,
            [true, true, true, false, false, false],
            low,
        ),
        (
            "low_not_short",
            None,
            1999,
            false,
            false,
            U,
            [true, true, true, false, false, false],
            low,
        ),
        (
            "au_cycle",
            None,
            0,
            false,
            false,
            U,
            [true, true, false, true, false, false],
            cycle,
        ),
        (
            "au_without_snapshot",
            None,
            0,
            false,
            false,
            U,
            [true, false, false, true, false, false],
            cycle,
        ),
        (
            "comparison_notice",
            None,
            0,
            false,
            false,
            U,
            [true, true, false, false, true, false],
            "EXPLICIT COMPARISON NOTICE",
        ),
        // The normal FREQ entry passes AU Cycle only, not the AAX-specific reason.
        (
            "aax_loop_first_sound",
            None,
            0,
            false,
            false,
            U,
            [true, true, false, false, false, false],
            wait,
        ),
        (
            "native_mismatch_after_input",
            None,
            0,
            true,
            true,
            U,
            [true, true, false, false, false, false],
            none,
        ),
        (
            "budget_boundary_2s",
            None,
            2000,
            false,
            false,
            U,
            [true, true, false, false, false, false],
            none,
        ),
        (
            "known_clock_window_not_ready",
            Some(W),
            1999,
            true,
            false,
            U,
            [true, true, false, false, false, false],
            wait,
        ),
        (
            "known_clock_no_match_after_2s",
            Some(U),
            2001,
            true,
            false,
            U,
            [true, true, false, false, false, false],
            none,
        ),
        (
            "completed_exact_window_control",
            Some(A),
            2000,
            true,
            false,
            U,
            [true, true, false, false, false, false],
            "PAIRED DATA BRANCH",
        ),
        (
            "completed_but_waiting_cxx_control",
            Some(A),
            2000,
            true,
            false,
            U,
            [true, true, false, false, false, true],
            wait,
        ),
    ];
    for (name, known, elapsed, seen, mismatch, fallback, flags, expected) in matrix {
        let status = known.unwrap_or_else(|| {
            first_pair_spectrum_gap_status(
                start,
                start + Duration::from_millis(elapsed),
                seen,
                mismatch,
                fallback,
            )
        });
        assert_eq!(paired_label(status, flags), expected, "{name}");
        assert_eq!(status == A, name.starts_with("completed_"), "{name}");
    }
}

#[test]
fn first_pair_preparation_is_not_reopened_by_loss_or_known_mismatch() {
    use SpectrumViewStatus::{Unavailable as U, WarmingUp as W};
    let start = Instant::now();
    let before = start + Duration::from_millis(1999);
    let full = start + WARMUP_LIMIT;
    assert_eq!(
        first_pair_spectrum_gap_status(start, before, false, false, U),
        W
    );
    assert_eq!(
        first_pair_spectrum_gap_status(start, full, false, false, U),
        U
    );
    assert_eq!(
        first_pair_spectrum_gap_status(start, before, true, false, U),
        U
    );
    assert_eq!(
        first_pair_spectrum_gap_status(start, before, true, true, W),
        U
    );
}

// Actual paired exchange tests, run in the real Rust suite on the authorized New Mac.
#[test]
fn ordinary_paired_freq_waits_to_deadline_without_ever_creating_a_difference() {
    let temp = tempfile::tempdir().unwrap();
    let pre_json = temp.path().join("pre.json");
    crate::atomic_file::write_bytes_atomic(&pre_json, b"{}").unwrap();
    let target = SpectrumTarget::from_pre_json("pre".into(), &pre_json).unwrap();
    let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    let post = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
    let clock = crate::spectrum_exchange::clock::TestClock::new();
    post.use_test_clock(&clock);
    post.set_post_visible(true);
    for (dt, want) in [
        (0, SpectrumViewStatus::WarmingUp),
        (1999, SpectrumViewStatus::WarmingUp),
        (1, SpectrumViewStatus::Unavailable),
    ] {
        clock.advance(Duration::from_millis(dt));
        assert!(post.post_tick("post", Some(target.clone())));
        let view = post.try_view().unwrap();
        assert_eq!(view.status, want);
        assert!(view.difference.is_none());
        assert_eq!(view.spectrum_timeline.frames().count(), 0);
    }
    post.shutdown();
    runtime.shutdown_and_join();
}

#[test]
fn ordinary_paired_freq_lost_observed_clock_is_not_a_new_startup() {
    let temp = tempfile::tempdir().unwrap();
    let pre_json = temp.path().join("pre.json");
    crate::atomic_file::write_bytes_atomic(&pre_json, b"{}").unwrap();
    let target = SpectrumTarget::from_pre_json("pre".into(), &pre_json).unwrap();
    let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    let post = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
    let clock = crate::spectrum_exchange::clock::TestClock::new();
    post.use_test_clock(&clock);
    post.set_post_visible(true);
    assert!(post.post_tick("post", Some(target.clone())));
    runtime.observe_legacy_presentation_for_test();
    clock.advance(Duration::from_millis(1));
    assert!(post.post_tick("post", Some(target.clone())));
    assert!(
        post.post_session
            .lock()
            .unwrap()
            .as_ref()
            .unwrap()
            .spectrum_pair_clock_seen
    );
    runtime.note_analysis_clock_drop_from_audio();
    clock.advance(Duration::from_millis(1));
    assert!(post.post_tick("post", Some(target)));
    let view = post.try_view().unwrap();
    assert_eq!(view.status, SpectrumViewStatus::Unavailable);
    assert!(view.difference.is_none());
    assert_eq!(view.spectrum_timeline.frames().count(), 0);
    post.shutdown();
    runtime.shutdown_and_join();
}

#[test]
fn clock_loss_between_post_ticks_never_reopens_first_pair_startup() {
    let temp = tempfile::tempdir().unwrap();
    let first_json = temp.path().join("first/pre.json");
    let next_json = temp.path().join("next/pre.json");
    crate::atomic_file::write_bytes_atomic(&first_json, b"{}").unwrap();
    crate::atomic_file::write_bytes_atomic(&next_json, b"{}").unwrap();
    let first = SpectrumTarget::from_pre_json("first".into(), &first_json).unwrap();
    let next = SpectrumTarget::from_pre_json("next".into(), &next_json).unwrap();
    let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    let post = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
    let clock = crate::spectrum_exchange::clock::TestClock::new();
    post.use_test_clock(&clock);
    post.set_post_visible(true);
    assert!(post.post_tick("post", Some(first.clone())));
    assert_eq!(
        post.try_view().unwrap().status,
        SpectrumViewStatus::WarmingUp
    );
    assert!(runtime.push_block_from_audio(&[0.15; 512], 2, Some(0)));
    runtime.note_analysis_clock_drop_from_audio(); // No POST tick or worker completion in between.
    assert_eq!(runtime.spectrum_clock_kind(), None);
    assert!(runtime.spectrum_clock_was_observed());
    clock.advance(Duration::from_millis(1));
    assert!(post.post_tick("post", Some(first.clone())));
    let view = post.try_view().unwrap();
    assert_eq!(view.status, SpectrumViewStatus::Unavailable);
    assert!(view.difference.is_none());
    assert!(
        post.post_session
            .lock()
            .unwrap()
            .as_ref()
            .unwrap()
            .spectrum_pair_clock_seen
    );

    // A new pair must not borrow the previous pair's startup witness.
    clock.advance(Duration::from_millis(1));
    assert!(post.post_tick("post", Some(next)));
    assert_eq!(
        post.try_view().unwrap().status,
        SpectrumViewStatus::WarmingUp
    );
    assert!(!runtime.spectrum_clock_was_observed());
    post.shutdown();
    runtime.shutdown_and_join();
}

#[test]
fn busy_first_freq_pair_prepares_before_deadline_and_expires_at_deadline() {
    let temp = tempfile::tempdir().unwrap();
    let pre_json = temp.path().join("pre.json");
    crate::atomic_file::write_bytes_atomic(&pre_json, b"{}").unwrap();
    let target = SpectrumTarget::from_pre_json("pre".into(), &pre_json).unwrap();
    let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    let post = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
    let clock = crate::spectrum_exchange::clock::TestClock::new();
    post.use_test_clock(&clock);
    post.set_post_visible(true);
    assert!(post.post_tick("post", Some(target.clone())));
    for (advance, expected) in [
        (1_999, SpectrumViewStatus::WarmingUp),
        (1, SpectrumViewStatus::Unavailable),
    ] {
        clock.advance(Duration::from_millis(advance));
        let session = post.post_session.lock().unwrap().as_ref().unwrap().clone();
        runtime.while_watch_spectrum_busy_for_test(|| {
            assert!(post.join_post_view_after_read(&session, &target, post.clock_now(), || {}));
        });
        let view = post.try_view().unwrap();
        assert_eq!(view.status, expected);
        assert!(view.difference.is_none());
        assert!(view.spectrum_timeline.newest().is_none());
    }
    post.shutdown();
    runtime.shutdown_and_join();
}

#[test]
fn first_paired_freq_pcm_during_read_is_not_clock_loss() {
    for lost_before_read_finishes in [false, true] {
        let temp = tempfile::tempdir().unwrap();
        let pre_json = temp.path().join("pre.json");
        crate::atomic_file::write_bytes_atomic(&pre_json, b"{}").unwrap();
        let target = SpectrumTarget::from_pre_json("pre".into(), &pre_json).unwrap();
        let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
        let post = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
        let clock = crate::spectrum_exchange::clock::TestClock::new();
        post.use_test_clock(&clock);
        post.set_post_visible(true);
        assert!(post.post_tick("post", Some(target.clone())));
        let session = post.post_session.lock().unwrap().as_ref().unwrap().clone();
        assert!(session.started_at.is_some());
        assert!(!session.spectrum_pair_clock_seen);
        assert!(!runtime.spectrum_clock_was_observed());
        clock.advance(Duration::from_millis(1));
        assert!(
            post.join_post_view_after_read(&session, &target, post.clock_now(), || {
                assert!(runtime.push_block_from_audio(&[0.15; 512], 2, Some(0)));
                assert!(runtime.spectrum_clock_was_observed());
                if lost_before_read_finishes {
                    runtime.note_analysis_clock_drop_from_audio();
                    assert_eq!(runtime.spectrum_clock_kind(), None);
                } else {
                    assert!(runtime.spectrum_clock_kind().is_some());
                }
            })
        );
        let view = post.try_view().unwrap();
        let expected = if lost_before_read_finishes {
            SpectrumViewStatus::Unavailable
        } else {
            SpectrumViewStatus::WarmingUp
        };
        assert_eq!(view.status, expected);
        assert!(view.difference.is_none());
        assert_eq!(view.spectrum_timeline.frames().count(), 0);
        assert!(
            post.post_session
                .lock()
                .unwrap()
                .as_ref()
                .unwrap()
                .spectrum_pair_clock_seen
        );
        if !lost_before_read_finishes {
            runtime.note_analysis_clock_drop_from_audio();
            clock.advance(Duration::from_millis(1));
            assert!(post.post_tick("post", Some(target)));
            assert_eq!(
                post.try_view().unwrap().status,
                SpectrumViewStatus::Unavailable
            );
        }
        post.shutdown();
        runtime.shutdown_and_join();
    }
}
