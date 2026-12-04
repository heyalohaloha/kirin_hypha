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

#[test]
fn only_two_distinct_long_cells_establish_or_replace_exact_k() {
    use crate::meter_session::TimeAuxiliaryClock;
    use crate::AuxiliaryClockSource::{AudioUnitRender, Vst3Continuous};

    let mut session = MeterSession::new_in_epoch(48000, ChannelLayout::mono(), 1).unwrap();
    feed_with_host_pass(&mut session, 1, 1, 0.5);
    let template = session.time_raw_tail(1).pop().unwrap().wire;
    let points = |slot, offset, source| {
        let x = 48_000_i64 + slot * 4_800_i64;
        let pre = TimeWirePoint {
            observed: x as u64,
            endpoint: Some(x),
            auxiliary: TimeAuxiliaryClock::new(Vst3Continuous, x),
            ..template
        };
        let post = TimeWirePoint {
            auxiliary: TimeAuxiliaryClock::new(source, x + offset),
            ..pre
        };
        (pre, post)
    };
    let mut state = auxiliary::Alignment::default();
    let (p1, q1) = points(1, 10, Vst3Continuous);
    let (p2, q2) = points(2, 10, Vst3Continuous);
    let (p3, q3) = points(3, 11, Vst3Continuous);
    let (p4, q4) = points(4, 11, Vst3Continuous);
    state.observe_sources(p1, q1);

    state.learn(p1, q1, false);
    state.learn(p2, q2, false);
    assert!(
        state.allows(p3, q3, false),
        "short cold runs must not teach K"
    );

    state.learn(p1, q1, true);
    state.learn(p1, q1, true);
    assert!(
        state.allows(p3, q3, false),
        "polling one cell must not teach K"
    );
    state.learn(p2, q2, true);
    assert!(!state.allows(p3, q3, false), "known K is exact");
    state.clear_pending(); // STOP / seek retires an incomplete probe, not the established K.
    state.learn(p3, q3, false);
    state.learn(p4, q4, false);
    assert!(
        !state.allows(p4, q4, false),
        "a short repetitive alias must not replace K"
    );
    assert!(
        state.allows(p2, q2, false),
        "confirmed offset remains usable"
    );

    state.learn(p3, q3, true);
    assert!(
        !state.allows(p3, q3, true),
        "one long cell does not replace known K"
    );
    state.learn(p4, q4, true);
    assert!(
        state.allows(p4, q4, true),
        "two matching long cells confirm a new K"
    );
    assert!(!state.allows(p2, q2, false));

    let (_, switched) = points(4, 11, AudioUnitRender);
    state.observe_sources(p4, switched);
    assert!(
        state.allows(p4, switched, true),
        "mixed source keeps legacy behavior"
    );
    state.observe_sources(p3, q3);
    assert!(
        state.allows(p2, q2, false),
        "returning source cannot restore discarded K"
    );
}

#[test]
fn aux_outage_requires_two_complete_cells_and_return_requires_recalibration() {
    use crate::meter_session::TimeAuxiliaryClock;
    use crate::AuxiliaryClockSource::Vst3Continuous;

    for missing_pre in [false, true] {
        let mut pre = MeterSession::new_in_epoch(48_000, ChannelLayout::mono(), 1).unwrap();
        let mut post = MeterSession::new_in_epoch(48_000, ChannelLayout::mono(), 2).unwrap();
        feed_with_host_pass(&mut pre, 1, 1, 0.1);
        feed_with_host_pass(&mut post, 1, 1, 0.1);
        let a = pre.time_raw_tail(1).pop().unwrap().wire;
        let b = post.time_raw_tail(1).pop().unwrap();
        let cell = |i: i64, available: bool, offset: i64| {
            let at = 96_000_i64 + i * 4_800;
            let point = |prior: TimeWirePoint, present, drift| TimeWirePoint {
                observed: at as u64,
                endpoint: Some(at),
                continuous_frames: at as u64,
                auxiliary: if present {
                    TimeAuxiliaryClock::new(Vst3Continuous, at + drift)
                } else {
                    None
                },
                ..prior
            };
            let pre = point(a, available || !missing_pre, 0);
            let post = TimeRawPoint {
                wire: point(b.wire, available || missing_pre, offset),
                completed: b.completed,
            };
            (pre, post)
        };
        let mut state = TimeComparisonState::default();
        let mut history = MeterHistory::new();
        let read = |state: &mut TimeComparisonState, history: &mut MeterHistory, rows: &[_]| {
            let (points, post): (Vec<_>, Vec<_>) = rows.iter().cloned().unzip();
            state.ingest(
                Some(&TimePublication {
                    span: a.span,
                    points,
                }),
                &post,
                history,
            );
            state.point.is_some()
        };
        assert!(read(
            &mut state,
            &mut history,
            &[cell(0, true, 10), cell(1, true, 10)]
        ));
        state.fail(TimeComparisonReason::Stopped);
        assert!(read(&mut state, &mut history, &[cell(2, true, 10)]));
        let isolated = [cell(3, false, 10)];
        assert!(read(&mut state, &mut history, &isolated));
        assert!(read(&mut state, &mut history, &isolated)); // Repeated polling is not a second cell.
        assert!(read(&mut state, &mut history, &[cell(4, true, 10)]));
        assert!(read(
            &mut state,
            &mut history,
            &[cell(5, false, 10), cell(6, false, 10)]
        ));
        if !missing_pre {
            // POST's recovered AUX is already visible; PRE's still on the preceding endpoint.
            let points = vec![cell(6, false, 10).0];
            state.ingest(
                Some(&TimePublication {
                    span: a.span,
                    points,
                }),
                &[cell(7, true, 10).1],
                &mut history,
            );
            assert!(
                state.point.is_none(),
                "publication lag cannot show the old no-AUX point"
            );
        }
        assert!(!read(&mut state, &mut history, &[cell(7, true, 10)]));
        assert!(!read(&mut state, &mut history, &[cell(8, true, 11)]));
        assert!(read(&mut state, &mut history, &[cell(9, true, 11)]));
    }
}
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
