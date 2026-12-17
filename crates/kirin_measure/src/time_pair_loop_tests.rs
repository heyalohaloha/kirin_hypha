//! A LOOP wrap repeats every position. When one side's Measure Thread lags, the late points of
//! its previous pass carry the same positions as the other side's new pass; joining them would
//! subtract two different passes (a wrong PRE/POST pair).
use super::*;
use crate::{channel_layout::ChannelLayout, MeterClockStart, MeterSession};

const LOOP: i64 = 96_000;
const BLOCK: usize = 480;

/// A pass of the loop: one capture epoch, a level per pass.
fn feed(session: &mut MeterSession, from: i64, to: i64, epoch: u64, level: f64) {
    let mut position = from;
    while position < to {
        let frames = BLOCK.min((to - position) as usize);
        let samples: Vec<_> = (position..position + frames as i64)
            .map(|n| level * (n as f64 * std::f64::consts::TAU * 997.0 / 48000.0).sin())
            .collect();
        assert!(session.push_active_at(
            &samples,
            MeterClockStart {
                position_samples: Some(position),
                epoch: Some(epoch),
                source: CaptureClockSource::ProjectTimeline,
                ..Default::default()
            }
        ));
        position += frames as i64;
    }
}

fn join(pre: &MeterSession, post: &MeterSession, state: &mut TimeComparisonState) {
    let points = pre.time_raw_tail(METER_HISTORY_EXCHANGE_POINTS);
    let publication = TimePublication {
        span: pre.time_source_span(),
        points: points.iter().map(|p| p.wire).collect(),
    };
    state.ingest(
        Some(&publication),
        &post.time_raw_tail(64),
        &mut MeterHistory::new(),
    );
}

/// Every joined point compares the same pass: identical audio on both sides gives zero.
fn assert_same_pass(state: &TimeComparisonState, when: &str) {
    if let Some(point) = state.point.as_ref() {
        for value in point.wire.values.iter().take(3).flatten() {
            assert!(value.abs() < 1e-6, "{when}: joined two passes, Δ {value}");
        }
    }
}

#[test]
fn a_lagging_side_never_pairs_its_previous_pass_with_the_new_one() {
    for lagging_pre in [true, false] {
        let mut pre = MeterSession::new_in_epoch(48000, ChannelLayout::mono(), 1).unwrap();
        let mut post = MeterSession::new_in_epoch(48000, ChannelLayout::mono(), 2).unwrap();
        let mut state = TimeComparisonState::default();
        let (lag, ahead) = if lagging_pre {
            (&mut pre, &mut post)
        } else {
            (&mut post, &mut pre)
        };
        // Pass 1 (quiet) on both, then the side ahead wraps into pass 2 (loud) while the lagging
        // side is still measuring the last third of pass 1.
        feed(ahead, 0, LOOP, 1, 0.1);
        feed(lag, 0, 2 * LOOP / 3, 1, 0.1);
        let (pre_ref, post_ref) = if lagging_pre {
            (&*lag, &*ahead)
        } else {
            (&*ahead, &*lag)
        };
        join(pre_ref, post_ref, &mut state);
        assert_same_pass(&state, "before the wrap");
        feed(ahead, 0, LOOP, 2, 0.5);
        let mut joined_late_pass_one = false;
        let mut position = 2 * LOOP / 3;
        while position < LOOP {
            feed(lag, position, position + 4_800, 1, 0.1);
            position += 4_800;
            let (pre_ref, post_ref) = if lagging_pre {
                (&*lag, &*ahead)
            } else {
                (&*ahead, &*lag)
            };
            join(pre_ref, post_ref, &mut state);
            assert_same_pass(&state, "the lagging side finishes pass 1");
            joined_late_pass_one |= state.point.is_some();
        }
        assert!(
            !joined_late_pass_one,
            "no comparison until both sides are in pass 2"
        );
        // The lagging side wraps and catches up; then both play the next pass together. The
        // comparison resumes on the new pass and joins only the same pass.
        feed(lag, 0, LOOP, 2, 0.5);
        let mut resumed = false;
        let mut position = 0;
        while position < LOOP / 4 {
            feed(&mut pre, position, position + 4_800, 3, 0.3);
            feed(&mut post, position, position + 4_800, 3, 0.3);
            position += 4_800;
            join(&pre, &post, &mut state);
            assert_same_pass(&state, "both on the next pass");
            resumed |= state.point.is_some();
        }
        assert!(resumed, "the comparison resumes once both sides moved on");
    }
}

#[test]
fn a_side_two_passes_behind_waits_until_it_reaches_the_same_pass() {
    let mut pre = MeterSession::new_in_epoch(48000, ChannelLayout::mono(), 1).unwrap();
    let mut post = MeterSession::new_in_epoch(48000, ChannelLayout::mono(), 2).unwrap();
    let mut state = TimeComparisonState::default();
    feed(&mut post, 0, LOOP, 1, 0.1);
    feed(&mut pre, 0, LOOP / 2, 1, 0.1);
    join(&pre, &post, &mut state);
    assert_same_pass(&state, "before the wraps");
    // POST plays two more passes while PRE is still in the first one.
    feed(&mut post, 0, LOOP, 2, 0.5);
    feed(&mut post, 0, LOOP, 3, 0.3);
    for (from, to, epoch, level) in [(LOOP / 2, LOOP, 1, 0.1), (0, LOOP, 2, 0.5)] {
        let mut position = from;
        while position < to {
            feed(&mut pre, position, position + 4_800, epoch, level);
            position += 4_800;
            join(&pre, &post, &mut state);
            assert_same_pass(&state, "PRE catches up through older passes");
            assert!(
                state.point.is_none(),
                "no comparison before PRE reaches pass 3"
            );
        }
    }
    // PRE reaches pass 3: the passes match again, then both play on together.
    feed(&mut pre, 0, LOOP, 3, 0.3);
    join(&pre, &post, &mut state);
    assert_same_pass(&state, "both in pass 3");
    let mut resumed = state.point.is_some();
    let mut position = 0;
    while position < LOOP / 4 {
        feed(&mut pre, position, position + 4_800, 4, 0.2);
        feed(&mut post, position, position + 4_800, 4, 0.2);
        position += 4_800;
        join(&pre, &post, &mut state);
        assert_same_pass(&state, "both on the next pass");
        resumed |= state.point.is_some();
    }
    assert!(resumed, "the comparison resumes once PRE caught up");
}

#[test]
fn a_side_that_skipped_audio_across_a_wrap_is_not_held_forever() {
    // POST pauses mid pass 1 (a bypass, a silent bus) and resumes in pass 2 at the position it
    // left: it never measured the wrap, so its total move differs from PRE's by the audio it
    // skipped. Both now measure the same pass; once POST has measured more than that difference
    // without catching up, the comparison returns instead of waiting for a transport stop.
    let mut pre = MeterSession::new_in_epoch(48000, ChannelLayout::mono(), 1).unwrap();
    let mut post = MeterSession::new_in_epoch(48000, ChannelLayout::mono(), 2).unwrap();
    let mut state = TimeComparisonState::default();
    feed(&mut pre, 0, LOOP / 2, 1, 0.1);
    feed(&mut post, 0, LOOP / 2, 1, 0.1);
    join(&pre, &post, &mut state);
    assert!(state.point.is_some(), "pass 1 compares");
    post.pause();
    feed(&mut pre, LOOP / 2, LOOP, 1, 0.1);
    feed(&mut pre, 0, LOOP / 2, 2, 0.5);
    join(&pre, &post, &mut state);
    let mut resumed_at = None;
    let mut position = LOOP / 2;
    while position < LOOP {
        feed(&mut pre, position, position + 4_800, 2, 0.5);
        feed(&mut post, position, position + 4_800, 2, 0.5);
        position += 4_800;
        join(&pre, &post, &mut state);
        assert_same_pass(&state, "the same pass after POST resumed");
        if state.point.is_some() && resumed_at.is_none() {
            resumed_at = Some(position);
        }
    }
    let mut position = 0;
    while resumed_at.is_none() && position < LOOP {
        feed(&mut pre, position, position + 4_800, 3, 0.3);
        feed(&mut post, position, position + 4_800, 3, 0.3);
        position += 4_800;
        join(&pre, &post, &mut state);
        assert_same_pass(&state, "the next pass together");
        resumed_at = state.point.is_some().then_some(position);
    }
    assert!(
        resumed_at.is_some(),
        "the hold ends once POST measured past the difference"
    );
}

/// Host position wraps; its optional continuous frame counter does not. The worker's local epoch
/// and observed count cannot prove that the two tails happened in the same physical loop pass.
fn feed_with_host_pass(session: &mut MeterSession, host_pass: i64, local_epoch: u64, level: f64) {
    for position in (0..LOOP).step_by(BLOCK) {
        let samples: Vec<_> = (position..position + BLOCK as i64)
            .map(|n| level * (n as f64 * std::f64::consts::TAU * 997.0 / 48000.0).sin())
            .collect();
        assert!(session.push_active_at(
            &samples,
            MeterClockStart {
                playback_start: Some(0),
                position_samples: Some(position),
                epoch: Some(local_epoch),
                source: CaptureClockSource::ProjectTimeline,
                auxiliary: crate::AuxiliaryClockSamples {
                    source: crate::AuxiliaryClockSource::Vst3Continuous,
                    samples: Some((host_pass - 1) * LOOP + position),
                },
                ..Default::default()
            }
        ));
    }
}

#[test]
fn first_view_cannot_pair_one_pass_late_at_the_same_endpoint() {
    for lagging_pre in [false, true] {
        let mut pre = MeterSession::new_in_epoch(48000, ChannelLayout::mono(), 1).unwrap();
        let mut post = MeterSession::new_in_epoch(48000, ChannelLayout::mono(), 2).unwrap();
        let mut state = TimeComparisonState::default();
        feed_with_host_pass(&mut pre, 1, 1, 0.1);
        feed_with_host_pass(&mut post, 1, 1, 0.1);
        let ahead = if lagging_pre { &mut post } else { &mut pre };
        feed_with_host_pass(ahead, 2, 2, 0.5);
        join(&pre, &post, &mut state);
        assert!(
            state.point.is_none(),
            "lagging_pre={lagging_pre}: equal project endpoint is a different physical pass"
        );
    }
}

#[test]
fn skipped_pass_does_not_make_equal_local_epochs_the_same_physical_pass() {
    let mut pre = MeterSession::new_in_epoch(48000, ChannelLayout::mono(), 1).unwrap();
    let mut post = MeterSession::new_in_epoch(48000, ChannelLayout::mono(), 2).unwrap();
    feed_with_host_pass(&mut pre, 1, 1, 0.1);
    feed_with_host_pass(&mut post, 1, 1, 0.1);
    feed_with_host_pass(&mut pre, 2, 2, 0.5);
    // Model the entire second pass missing from POST's input. This is not an overflow reproducer.
    feed_with_host_pass(&mut post, 3, 2, 0.2);
    let mut state = TimeComparisonState::default();
    join(&pre, &post, &mut state);
    assert!(
        state.point.is_none(),
        "equal local epochs cannot replace a shared pass"
    );
}

#[test]
fn same_delayed_pass_still_compares_at_the_original_endpoint() {
    let mut pre = MeterSession::new_in_epoch(48000, ChannelLayout::mono(), 1).unwrap();
    let mut post = MeterSession::new_in_epoch(48000, ChannelLayout::mono(), 2).unwrap();
    feed_with_host_pass(&mut pre, 2, 1, 0.5);
    feed_with_host_pass(&mut post, 2, 1, 0.5);
    let mut state = TimeComparisonState::default();
    join(&pre, &post, &mut state);
    let point = state
        .point
        .as_ref()
        .expect("same delayed pass is still admitted");
    assert_eq!(point.wire.endpoint, Some(LOOP));
    assert!(
        point.wire.values[2].is_some_and(|value| value.abs() < 1e-6),
        "matched True Peak"
    );
    assert!(
        point.wire.values[0].is_some_and(|value| value.abs() < 1e-6),
        "matched loudness"
    );
}

#[test]
fn absent_different_or_unproved_short_aux_keeps_the_legacy_join() {
    use crate::meter_session::TimeAuxiliaryClock;
    use crate::AuxiliaryClockSource::{AudioUnitRender, Vst3Continuous};

    let mut pre = MeterSession::new_in_epoch(48000, ChannelLayout::mono(), 1).unwrap();
    let mut post = MeterSession::new_in_epoch(48000, ChannelLayout::mono(), 2).unwrap();
    feed_with_host_pass(&mut pre, 1, 1, 0.5);
    feed_with_host_pass(&mut post, 1, 1, 0.5);

    let original_pre = pre.time_raw_tail(1).pop().unwrap().wire;
    let original_post = post.time_raw_tail(1).pop().unwrap();
    for (remote_source, proved_long) in [
        (None, true),
        (Some(AudioUnitRender), true),
        (Some(Vst3Continuous), false),
    ] {
        let mut remote = original_pre;
        let mut local = original_post.clone();
        // The disagreement is intentionally large enough to trigger the wall only in a
        // positively long, same-source pair. The legacy controls must still show a value.
        remote.auxiliary = remote_source.and_then(|source| TimeAuxiliaryClock::new(source, 0));
        if !proved_long {
            remote.continuous_frames = 48_000;
            local.wire.continuous_frames = 48_000;
        }
        let publication = TimePublication {
            span: remote.span,
            points: vec![remote],
        };
        let mut state = TimeComparisonState::default();
        state.ingest(Some(&publication), &[local], &mut MeterHistory::new());
        let value = state.point.as_ref().and_then(|point| point.wire.values[2]);
        assert!(
            value.is_some_and(|value| value.abs() < 1e-6),
            "legacy route {remote_source:?}, {proved_long}"
        );
    }
}

#[path = "time_pair_auxiliary_clock_tests.rs"]
mod auxiliary_clock_tests;

#[test]
fn short_cycle_first_wrap_never_joins_two_passes_when_one_publication_is_late() {
    let short = 33_600; // 0.7 s; enough for M/TP, not for a 3 s PSR reading.
    for pre_ahead in [false, true] {
        let mut pre = MeterSession::new_in_epoch(48000, ChannelLayout::mono(), 1).unwrap();
        let mut post = MeterSession::new_in_epoch(48000, ChannelLayout::mono(), 2).unwrap();
        let mut state = TimeComparisonState::default();
        feed(&mut pre, 0, short, 1, 0.1);
        feed(&mut post, 0, short, 1, 0.1);
        join(&pre, &post, &mut state);
        assert!(state.point.is_some(), "prove pass 1 on both sides");
        if pre_ahead {
            feed(&mut pre, 0, short, 2, 0.5);
        } else {
            feed(&mut post, 0, short, 2, 0.5);
        }
        join(&pre, &post, &mut state);
        assert!(
            state.point.is_none(),
            "no output while the matched endpoint crosses the first wrap on only one side"
        );
        if pre_ahead {
            feed(&mut post, 0, short, 2, 0.5);
        } else {
            feed(&mut pre, 0, short, 2, 0.5);
        }
        join(&pre, &post, &mut state);
        assert!(
            state.point.is_some(),
            "new proof from both sides resumes the short loop"
        );
        assert_same_pass(&state, "short synchronized pass 2");
    }
}

// Producer-independent draft: phases and render timing are explicit simulator inputs, not real DAW observations.
#[test]
fn calibrated_au_can_rejoin_same_short_pass_but_never_borrow_a_wider_window() {
    use crate::meter_session::TimeAuxiliaryClock;
    use crate::AuxiliaryClockSource::AudioUnitRender;

    let rate = 48_000_u64;
    let grid = rate / 10;
    let mut pre = MeterSession::new_in_epoch(rate as u32, ChannelLayout::stereo(), 1).unwrap();
    let mut post = MeterSession::new_in_epoch(rate as u32, ChannelLayout::stereo(), 2).unwrap();
    for step in 0..40 {
        let start = step * grid;
        let a: Vec<_> = (start..start + grid)
            .flat_map(|i| {
                let x = 0.15 * (std::f64::consts::TAU * 997.0 * i as f64 / rate as f64).sin();
                [x, x * 0.71]
            })
            .collect();
        let b: Vec<_> = a.iter().map(|x| x * 10_f64.powf(-6.0 / 20.0)).collect();
        let clock = MeterClockStart {
            position_samples: Some(start as i64),
            epoch: Some(1),
            playback_start: Some(0),
            source: CaptureClockSource::ProjectTimeline,
            ..Default::default()
        };
        assert!(pre.push_active_at(&a, clock) && post.push_active_at(&b, clock));
    }
    let a = pre.time_raw_tail(1).pop().unwrap().wire;
    let b = post.time_raw_tail(1).pop().unwrap();
    let cell = |wire: TimeWirePoint,
                run: u64,
                observed: u64,
                endpoint: i64,
                starts: i64,
                shift: i64,
                coverage: u64| {
        TimeWirePoint {
            run,
            observed,
            endpoint: Some(endpoint),
            playback_start: Some(starts),
            auxiliary: TimeAuxiliaryClock::new(AudioUnitRender, observed as i64 + shift),
            continuous_frames: coverage,
            latency_known: false,
            clock_origin: None,
            ..wire
        }
    };
    let compare = |state: &mut TimeComparisonState, pre: TimeWirePoint, post: TimeWirePoint| {
        state.ingest(
            Some(&TimePublication {
                span: pre.span,
                points: vec![pre],
            }),
            &[TimeRawPoint {
                wire: post,
                completed: b.completed,
            }],
            &mut MeterHistory::new(),
        );
    };
    let (seed, baseline) = (3 * rate, 3 * rate + grid);
    for seconds in [1, 2, 3, 5] {
        let mut state = TimeComparisonState::default();
        for at in [seed, baseline] {
            compare(
                &mut state,
                cell(a, 11, at, at as i64, 0, 0, at),
                cell(b.wire, 11, at, at as i64, 0, 32, at),
            );
        }
        // Cross a native wrap with the same exact current cell on both roles.
        let coverage = ((seconds * rate) - grid).min(4 * rate);
        let at = baseline + coverage;
        let end = coverage as i64;
        let new_pre = cell(a, 12, at, end, 0, 0, coverage);
        let new_post = cell(b.wire, 12, at, end, 32, 32, coverage);
        compare(&mut state, new_pre, new_post);
        let point = state
            .point
            .as_ref()
            .expect("continuous exact AU clocks prove this cell");
        assert!(point.wire.values[0].is_some_and(|d| (d + 6.0).abs() < 0.02));
        assert_eq!(point.wire.values[1].is_some(), coverage >= 3 * rate);
        // A lagging/different pass with the same project endpoint still has a different render endpoint.
        let another_pass = cell(b.wire, 13, at + seconds * rate, end, 32, 32, coverage);
        compare(&mut state, new_pre, another_pass);
        assert!(state.point.is_none());
        state.fail(TimeComparisonReason::Stopped);
        compare(&mut state, new_pre, new_post);
        assert!(
            state.point.is_none(),
            "stopped lineage cannot revive an old current pair"
        );
    }
}

#[test]
fn sub_grid_first_wrap_does_not_advance_a_time_comparison_without_a_complete_aperture() {
    let mut pre = MeterSession::new_in_epoch(48000, ChannelLayout::mono(), 1).unwrap();
    let mut post = MeterSession::new_in_epoch(48000, ChannelLayout::mono(), 2).unwrap();
    let mut state = TimeComparisonState::default();
    let prior = 48_000;
    let loop_start = 24_000;
    let loop_end = loop_start + 3_840; // 80 ms is below even one 100 ms publication slot.
    feed(&mut pre, 0, prior, 1, 0.1);
    feed(&mut post, 0, prior, 1, 0.1);
    join(&pre, &post, &mut state);
    let cutoff = state
        .point
        .as_ref()
        .expect("prove a prior comparison")
        .wire
        .observed;
    for pass in 2..=9 {
        feed(&mut post, loop_start, loop_end, pass, 0.5);
        join(&pre, &post, &mut state);
        if let Some(point) = state.point.as_ref() {
            assert!(
                point.wire.observed <= cutoff,
                "did not publish a new comparison with one side on a different short pass"
            );
        }
        feed(&mut pre, loop_start, loop_end, pass, 0.5);
        join(&pre, &post, &mut state);
        if let Some(point) = state.point.as_ref() {
            assert!(
                point.wire.observed <= cutoff,
                "no new fact without one completed aperture"
            );
        }
    }
}
