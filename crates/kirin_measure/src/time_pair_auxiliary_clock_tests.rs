//! Auxiliary-clock calibration, offset replacement, and recovery within a loop.
use super::*;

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

/// Studio Pro's AU counts each instance's render samples from its own insertion: a POST inserted a
/// minute after its PRE is a minute away from it, for as long as both live.
#[test]
fn au_instances_inserted_apart_still_compare_and_a_host_wide_clock_keeps_its_bound() {
    use crate::meter_session::TimeAuxiliaryClock;
    use crate::AuxiliaryClockSource::{self, AudioUnitRender, Vst3Continuous};

    let mut a = MeterSession::new_in_epoch(48_000, ChannelLayout::mono(), 1).unwrap();
    let mut b = MeterSession::new_in_epoch(48_000, ChannelLayout::mono(), 2).unwrap();
    feed_with_host_pass(&mut a, 1, 1, 0.1);
    feed_with_host_pass(&mut b, 1, 1, 0.1);
    let (a, b) = (
        a.time_raw_tail(1).pop().unwrap().wire,
        b.time_raw_tail(1).pop().unwrap(),
    );
    let shown = |source: AuxiliaryClockSource, offsets: &[i64]| -> Vec<bool> {
        let mut state = TimeComparisonState::default();
        let mut history = MeterHistory::new();
        offsets
            .iter()
            .enumerate()
            .map(|(i, offset)| {
                let at = 96_000_i64 + i as i64 * 4_800;
                let point = |prior: TimeWirePoint, drift: i64| TimeWirePoint {
                    observed: at as u64,
                    endpoint: Some(at),
                    continuous_frames: at as u64,
                    auxiliary: TimeAuxiliaryClock::new(source, at + drift),
                    ..prior
                };
                let post = TimeRawPoint {
                    wire: point(b.wire, *offset),
                    completed: b.completed,
                };
                let pre = TimePublication {
                    span: a.span,
                    points: vec![point(a, 0)],
                };
                state.ingest(Some(&pre), &[post], &mut history);
                state.point.is_some()
            })
            .collect()
    };
    let minute = 60 * 48_000;
    for apart in [minute, -minute, 48_001] {
        let seen = shown(AudioUnitRender, &[apart; 40]);
        assert!(seen[2..].iter().all(|shown| *shown), "{apart}: {seen:?}");
        // The host-wide clock of VST3: more than a second apart is another pass.
        assert!(shown(Vst3Continuous, &[apart; 40])[1..]
            .iter()
            .all(|shown| !shown));
    }
    // A pair that shares the host's clock keeps its bound: a lap away is another lap.
    let mut lap = vec![0; 10];
    lap.extend([96_000; 20]);
    assert!(shown(AudioUnitRender, &lap)[11..]
        .iter()
        .all(|shown| !shown));
    // Separate counters: a lap away is refused for a second, then it is the pair's own distance.
    let mut moved = vec![minute; 10];
    moved.extend([minute + 96_000; 20]);
    let seen = shown(AudioUnitRender, &moved);
    assert!(seen[10..19].iter().all(|shown| !shown), "{seen:?}");
    assert!(seen[20..].iter().all(|shown| *shown), "{seen:?}");
}
