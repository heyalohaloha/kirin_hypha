//! A cycle that wrapped before the first exact pair: a lap is not a failure. The view waits for a
//! wrap both sides are seen to make, then joins, without a stop and never across two passes.
use super::*;
use crate::spectrum_runtime::{SpectrumCycle, SpectrumLapOrigin};

const CADENCE: u64 = 1_600; // 30 frames a second at 48 kHz; one observation per frame.

struct Side {
    origin: Uuid,
    /// The pass at which this side's analyzer started: its lap counter is its own.
    started_pass: u64,
    lag: u64,
}

/// What a side has published after `processed` samples of a cycle of `cells` frames. The
/// publication holds the current pass only, and its level names that pass.
fn published(side: &Side, processed: u64, cells: u64) -> SpectrumHistory {
    let newest = processed / CADENCE;
    let pass = (newest - 1) / cells;
    let first = (pass * cells + 1).max(newest.saturating_sub(7));
    let mut history = SpectrumHistory::with_capacity();
    for cell in first..=newest {
        let end = (((cell - 1) % cells + 1) * CADENCE) as i64;
        history.push(frame(end, -20.0 - 3.0 * (pass % 5) as f32));
    }
    history.local_cycle = (pass > side.started_pass).then_some(SpectrumCycle {
        samples: cells * CADENCE,
        end: (cells * CADENCE) as i64,
    });
    history.set_lap_origin(SpectrumLapOrigin {
        origin: side.origin,
        lap: pass - side.started_pass,
    });
    history
}

struct Outcome {
    first_active: Option<u64>,
    unavailable: u64,
    worst_difference_db: f32,
}

fn run(
    cells: u64,
    block: u64,
    post_lag: u64,
    pre_lag: u64,
    pre_started: u64,
    pre_clock_cut: Option<u64>,
) -> Outcome {
    let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    runtime.observe_legacy_presentation_for_test();
    let coordinator = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
    let mut session = coordinator.new_post_session();
    session.started_at = Some(Instant::now() - WARMUP_LIMIT);
    // Both analyzers started in different passes, and the view opens after both have wrapped.
    let post = Side {
        origin: Uuid::new_v4(),
        started_pass: 1,
        lag: post_lag,
    };
    let mut pre = Side {
        origin: Uuid::new_v4(),
        started_pass: pre_started,
        lag: pre_lag,
    };
    let begin = 6 * cells + cells / 3;
    let now = Instant::now();
    let mut outcome = Outcome {
        first_active: None,
        unavailable: 0,
        worst_difference_db: 0.0,
    };
    for tick in 0..cells * 4 {
        if pre_clock_cut == Some(tick) {
            // One block without a clock: PRE's analyzer starts again with a counter of its own.
            pre.origin = Uuid::new_v4();
            pre.started_pass = (begin + tick - pre.lag - 1) / cells;
        }
        let processed = |side: &Side| (begin + tick - side.lag) * CADENCE / block * block;
        let local = published(&post, processed(&post), cells);
        let remote = published(&pre, processed(&pre), cells);
        store_joined_spectrum(
            &coordinator,
            &mut session,
            now + Duration::from_millis(34 * tick),
            Some(&local),
            Some(&remote),
        );
        let view = coordinator.try_view().unwrap();
        if view.status == SpectrumViewStatus::Unavailable {
            outcome.unavailable += 1;
        }
        if let Some(difference) = view.difference.as_ref() {
            outcome.first_active.get_or_insert(tick);
            for value in difference.raw_db.iter() {
                outcome.worst_difference_db = outcome.worst_difference_db.max(value.abs());
            }
        }
    }
    coordinator.shutdown();
    runtime.shutdown_and_join();
    outcome
}

#[test]
fn a_view_opened_after_the_cycle_wrapped_joins_within_two_passes_and_never_across_them() {
    for seconds in [2, 4, 16] {
        for block in [64, 512, 2_048] {
            // PRE ahead, level, and behind by up to three frames of publication.
            for (post_lag, pre_lag) in [(3, 0), (0, 0), (0, 1), (0, 3)] {
                for pre_started in [0, 3] {
                    let case = format!("{seconds}s/{block}/lag {post_lag}:{pre_lag}/{pre_started}");
                    let got = run(seconds * 30, block, post_lag, pre_lag, pre_started, None);
                    let first = got
                        .first_active
                        .unwrap_or_else(|| panic!("never joined: {case}"));
                    assert!(first <= seconds * 30 * 2 + 8, "late: {case} at {first}");
                    assert_eq!(got.unavailable, 0, "refused while cycling: {case}");
                    assert!(got.worst_difference_db < 1.0e-3, "crossed passes: {case}");
                }
            }
        }
    }
}

#[test]
fn a_one_block_clock_cut_while_waiting_only_moves_the_wait_to_the_next_wraps() {
    for seconds in [2, 4, 16] {
        // The view's first wrap is two thirds of a cycle in; a later cut is a rebuild the
        // handover answers with a new request.
        for cut in [1, seconds * 30 / 4, seconds * 30 / 2] {
            let got = run(seconds * 30, 512, 1, 0, 0, Some(cut));
            let first = got
                .first_active
                .unwrap_or_else(|| panic!("never: {seconds}s cut {cut}"));
            assert!(
                first <= seconds * 30 * 3 + 8,
                "late: {seconds}s cut {cut} at {first}"
            );
            assert_eq!(got.unavailable, 0, "refused: {seconds}s cut {cut}");
            assert!(
                got.worst_difference_db < 1.0e-3,
                "crossed passes: {seconds}s cut {cut}"
            );
        }
    }
}

#[test]
fn short_cycles_join_with_delayed_publications() {
    for cells in [6, 15, 30, 60] {
        for lag in 0..=3 {
            let got = run(cells, 64, 0, lag, 0, None);
            assert!(
                got.first_active.is_some(),
                "never joined: {cells} cells lag {lag}"
            );
            assert!(
                got.worst_difference_db < 1.0e-3,
                "crossed passes: {cells} cells lag {lag}"
            );
        }
    }
}

#[test]
fn short_cycle_rebuild_of_one_origin_waits_for_a_new_pair() {
    for cells in [6, 15, 30, 60] {
        for lag in 0..=3 {
            let got = run(cells, 64, 0, lag, 0, Some(1));
            assert!(
                got.first_active.is_some(),
                "never joined after rebuild: {cells} cells lag {lag}"
            );
            assert!(
                got.worst_difference_db < 1.0e-3,
                "crossed passes after rebuild: {cells} cells lag {lag}"
            );
        }
    }
}

fn pass(origin: Uuid, lap: u64, end: i64) -> SpectrumHistory {
    let mut history = SpectrumHistory::with_capacity();
    for endpoint in (4_800..=end).step_by(CADENCE as usize) {
        assert!(history.push(frame(endpoint, -10.0 * lap as f32)));
    }
    history.set_lap_origin(SpectrumLapOrigin { origin, lap });
    history.local_cycle = Some(SpectrumCycle {
        samples: 9_600,
        end: 9_600,
    });
    history
}

#[test]
fn alternating_wraps_keep_the_first_anchor_until_both_advance() {
    let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    runtime.observe_legacy_presentation_for_test();
    let coordinator = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
    let mut session = coordinator.new_post_session();
    let (post, pre) = (Uuid::new_v4(), Uuid::new_v4());
    let now = Instant::now();
    for (ms, a, b, left, right, expected) in [
        (0, 1, 1, 9_600, 9_600, false),
        (100, 2, 1, 4_800, 9_600, false),
        (134, 2, 2, 6_400, 4_800, true),
        (300, 3, 2, 4_800, 9_600, false),
        (334, 3, 3, 6_400, 4_800, true),
    ] {
        store_joined_spectrum(
            &coordinator,
            &mut session,
            now + Duration::from_millis(ms),
            Some(&pass(post, a, left)),
            Some(&pass(pre, b, right)),
        );
        let view = coordinator.try_view().unwrap();
        assert_eq!(view.difference.is_some(), expected, "{a}/{b}");
        if let Some(diff) = view.difference.as_ref() {
            assert_eq!(diff.presentation_end_samples, 4_800);
            assert!(diff.raw_db.iter().all(|&value| value == 0.0));
        }
    }
    coordinator.shutdown();
    runtime.shutdown_and_join();
}

#[test]
fn clock_stop_then_restart_drops_the_pending_wrap_even_at_the_same_position() {
    let temp = tempfile::tempdir().unwrap();
    let path = temp.path().join("pre.json");
    crate::atomic_file::write_bytes_atomic(&path, b"{}").unwrap();
    let target = SpectrumTarget::from_pre_json("pre".into(), &path).unwrap();
    let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    let coordinator = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
    coordinator.set_post_visible(true);
    assert!(coordinator.post_tick("post", Some(target.clone())));
    runtime.observe_legacy_presentation_for_test();
    assert!(coordinator.post_tick("post", Some(target.clone())));
    let (post, pre) = (Uuid::new_v4(), Uuid::new_v4());
    let observe = |a, b| {
        let mut slot = coordinator.post_session.lock().unwrap();
        let session = slot.as_mut().unwrap();
        store_joined_spectrum(
            &coordinator,
            session,
            Instant::now(),
            Some(&pass(post, a, 9_600)),
            Some(&pass(pre, b, 9_600)),
        );
        session.spectrum_first_lap.is_some()
    };
    assert!(observe(1, 1));
    assert!(observe(2, 1));
    runtime.note_analysis_clock_drop_from_audio();
    assert!(coordinator.post_tick("post", Some(target.clone())));
    assert!(coordinator
        .post_session
        .lock()
        .unwrap()
        .as_ref()
        .unwrap()
        .spectrum_first_lap
        .is_none());
    runtime.observe_legacy_presentation_for_test();
    assert!(coordinator.post_tick("post", Some(target)));
    assert!(observe(2, 2));
    assert!(coordinator.try_view().unwrap().difference.is_none());
    assert!(!observe(3, 3));
    assert!(coordinator.try_view().unwrap().difference.is_some());
    coordinator.shutdown();
    runtime.shutdown_and_join();
}

#[test]
fn worker_reports_the_local_cycle_span_and_clears_it_on_forward_seek() {
    let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    assert!(runtime.set_enabled(true));
    for (start, span) in [(48_000, None), (48_000, Some(9_600)), (96_000, None)] {
        for block in 0..75 {
            assert!(runtime.push_block_from_audio(&[0.25; 256], 2, Some(start + block * 128)));
            assert!(runtime.wait_for_input_for_test(Duration::from_secs(5)));
        }
        let history = runtime.try_history().unwrap();
        assert_eq!(
            history.newest().unwrap().presentation_end_samples,
            start + 9_600
        );
        assert_eq!(
            history.local_cycle,
            span.map(|samples| SpectrumCycle {
                samples,
                end: start + 9_600,
            })
        );
    }
    runtime.shutdown_and_join();
}

/// A 4096-sample aperture cannot replace the tail until the third 30 Hz tick.
/// Delay the publication of the whole PRE history, including that hold.
#[test]
fn opening_during_full_aperture_refill_never_pairs_the_tail_with_the_next_pass() {
    let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
    runtime.observe_legacy_presentation_for_test();
    let coordinator = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
    let (post, pre) = (Uuid::new_v4(), Uuid::new_v4());
    let now = Instant::now();
    let published = |origin, tick: u64| {
        let lap = tick / 6;
        match tick % 6 {
            0..=2 => pass(origin, lap - 1, 9_600),
            cell => pass(origin, lap, (cell * CADENCE) as i64),
        }
    };
    for lag in 0..=3 {
        for phase in 0..6 {
            let mut session = coordinator.new_post_session();
            let mut joined = false;
            for offset in 0..18 {
                let tick = 18 + phase + offset;
                let local = published(post, tick);
                let remote = published(pre, tick - lag);
                store_joined_spectrum(
                    &coordinator,
                    &mut session,
                    now + Duration::from_millis(34 * offset),
                    Some(&local),
                    Some(&remote),
                );
                if let Some(diff) = coordinator.try_view().unwrap().difference.as_ref() {
                    assert!(
                        diff.raw_db.iter().all(|&value| value == 0.0),
                        "crossed passes at phase {phase}, lag {lag}, tick {tick}"
                    );
                    joined = true;
                }
            }
            assert!(joined, "no match at phase {phase}, lag {lag}");
        }
    }
    coordinator.shutdown();
    runtime.shutdown_and_join();
}
