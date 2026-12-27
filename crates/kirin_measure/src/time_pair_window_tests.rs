use super::*;
use crate::channel_layout::ChannelLayout;
use crate::{MeterClockStart, MeterSession, PresentationLatencySamples, PresentationLatencySource};

fn push(session: &mut MeterSession, start: i64, gain: f64, reported_latency: bool) {
    let samples: Vec<_> = (start..start + 4800)
        .map(|n| gain * (n as f64 * std::f64::consts::TAU * 997.0 / 48000.0).sin())
        .collect();
    assert!(session.push_active_at(
        &samples,
        MeterClockStart {
            position_samples: Some(start),
            epoch: Some(1),
            source: CaptureClockSource::ProjectTimeline,
            presentation_latency: if reported_latency {
                PresentationLatencySamples {
                    source: PresentationLatencySource::Vst3,
                    input: Some(0),
                    output: Some(0),
                }
            } else {
                PresentationLatencySamples::default()
            },
            ..Default::default()
        }
    ));
}

#[test]
fn resumed_pair_cannot_compare_the_old_window_with_a_new_instances_window() {
    for reported_latency in [false, true] {
        let mut pre = MeterSession::new_in_epoch(48000, ChannelLayout::mono(), 1).unwrap();
        let mut post = MeterSession::new_in_epoch(48000, ChannelLayout::mono(), 2).unwrap();
        for slot in 0..30 {
            push(&mut post, slot * 4800, 0.02, reported_latency);
        }
        post.pause(); // Session summary and absolute readings intentionally survive.
        let mut state = TimeComparisonState::default();
        let mut history = MeterHistory::new();
        for slot in 0..32 {
            push(&mut pre, 192000 + slot * 4800, 0.2, reported_latency);
            push(&mut post, 192000 + slot * 4800, 0.2, reported_latency);
            let remote = pre.time_raw_tail(64);
            let local = post.time_raw_tail(64);
            let publication = TimePublication {
                span: remote[0].wire.span,
                points: remote.iter().map(|p| p.wire).collect(),
            };
            state.ingest(Some(&publication), &local, &mut history);
            assert_eq!(
                local.last().unwrap().wire.continuous_frames,
                (slot as u64 + 1) * 4800
            );
            // The old window started POST's clock elsewhere: without a reported latency nothing
            // proves that both clocks agree, so there is neither a comparison nor a reason to wait.
            assert_eq!(
                state.reference_window_pending,
                reported_latency && (3..29).contains(&slot)
            );
            assert_eq!(
                state.point.is_some(),
                reported_latency && slot >= 3,
                "only a proven clock compares, from the exact 400 ms CREST boundary"
            );
            if let Some(point) = &state.point {
                if slot < 29 {
                    assert!(point.wire.values[3].is_none());
                } else {
                    assert!(point.wire.values[3].unwrap().abs() < 0.001);
                }
                assert!(point.wire.values[0].unwrap().abs() < 0.001);
                assert!(point.wire.crest.unwrap().abs() < 0.001);
            }
        }
        assert_eq!(post.snapshot().active_frames, 62 * 4800);
        state.fail(TimeComparisonReason::Stopped);
        assert!(!state.reference_window_pending);
        let mut silence = pre.time_raw_tail(32);
        for point in &mut silence {
            point.wire.crest = None;
            point.wire.continuous_frames = 4800 * 29;
        }
        let mut no_signal = TimeComparisonState::default();
        let remote = TimePublication {
            span: silence[0].wire.span,
            points: silence.into_iter().map(|p| p.wire).collect(),
        };
        no_signal.ingest(
            Some(&remote),
            &post.time_raw_tail(32),
            &mut MeterHistory::new(),
        );
        assert!(
            !no_signal.reference_window_pending,
            "missing real paired CREST is not a positive window reason"
        );
    }
}

#[test]
fn missing_window_provenance_is_rejected_but_optional_latency_does_not_gate_delta() {
    let mut session = MeterSession::new_in_epoch(48000, ChannelLayout::mono(), 1).unwrap();
    for slot in 0..32 {
        push(&mut session, slot * 4800, 0.2, true);
    }
    let point = session.time_raw_tail(1)[0].wire;
    for metric in [0, 1, 2, 3, 5] {
        assert!(point.window_proven(metric));
        assert!(crate::meter_session::TimeWirePoint {
            latency_known: false,
            ..point
        }
        .window_proven(metric));
        assert!(!crate::meter_session::TimeWirePoint {
            continuous_frames: 0,
            ..point
        }
        .window_proven(metric));
    }
}

#[test]
fn grid_endpoints_need_a_shared_clock_origin_when_latency_is_unreported() {
    let mut session = MeterSession::new_in_epoch(48000, ChannelLayout::mono(), 1).unwrap();
    for slot in 0..32 {
        push(&mut session, slot * 4800, 0.2, false);
    }
    let point = session.time_raw_tail(1)[0].wire;
    assert_eq!(point.clock_origin, Some(0));
    assert!(point.comparison_clock_proven(point));
    for origin in [None, Some(1), Some(4096), Some(4800)] {
        let shifted = crate::meter_session::TimeWirePoint {
            clock_origin: origin,
            playback_start: None,
            ..point
        };
        assert!(!point.comparison_clock_proven(shifted));
        assert!(!shifted.comparison_clock_proven(point));
    }
    let mut old = serde_json::to_value(point).unwrap();
    old.as_object_mut().unwrap().remove("clock_origin");
    let old: crate::meter_session::TimeWirePoint = serde_json::from_value(old).unwrap();
    assert_eq!(old.clock_origin, None);
    assert!(!point.comparison_clock_proven(old));
    session.pause();
    session.reset();
    push(&mut session, 192733, 0.2, false);
    push(&mut session, 197533, 0.2, false);
    assert!(!session.time_raw_tail(1).is_empty());
    assert!(session
        .time_raw_tail(1)
        .iter()
        .all(|p| p.wire.clock_origin == Some(0)));
}

// H810 native candidate: real MeterSession and pair ingestion; no DAW.
// Reported zero latency uses the common project-timeline clock.
#[test]
fn h810_known_constant_gain_over_seven_lengths() {
    for (gain, expected) in [(0.2, 0.0), (0.2 * 10f64.powf(-6.0 / 20.0), -6.0)] {
        for slots in [2, 4, 10, 20, 30, 50, 100] {
            let mut pre = MeterSession::new_in_epoch(48000, ChannelLayout::mono(), 1).unwrap();
            let mut post = MeterSession::new_in_epoch(48000, ChannelLayout::mono(), 2).unwrap();
            let mut state = TimeComparisonState::default();
            let mut history = MeterHistory::new();
            for slot in 0..slots {
                push(&mut pre, slot * 4800, 0.2, true);
                push(&mut post, slot * 4800, gain, true);
                // 送る側と同じ点数。64 点は 1 通の上限を超えて届かない扱いになる。
                let remote = pre.time_raw_tail(METER_HISTORY_EXCHANGE_POINTS);
                let local = post.time_raw_tail(64);
                let publication = TimePublication {
                    span: remote[0].wire.span,
                    points: remote.iter().map(|p| p.wire).collect(),
                };
                state.ingest(Some(&publication), &local, &mut history);
            }
            if slots < 4 {
                assert!(state.point.is_none());
            } else {
                let values = state.point.as_ref().expect("same-clock window").wire.values;
                assert!((values[0].expect("M") - expected).abs() <= 0.1);
                if slots >= 30 {
                    assert!((values[1].expect("S") - expected).abs() <= 0.1);
                } else {
                    assert!(values[1].is_none());
                }
            }
        }
    }
}
