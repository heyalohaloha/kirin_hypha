use super::*;
use crate::channel_layout::ChannelLayout;
use crate::{CaptureClockSource, MeterClockStart, MeterSession};

#[test]
fn level_codes_are_half_db_steps_above_the_floor() {
    assert_eq!(level_code(1.0), 241);
    assert_eq!(level_code(0.25), 229);
    assert_eq!(level_code(0.0), 1);
    assert_eq!(level_code(1e-30), 1);
    assert_eq!(level_code(1e9), 255);
    assert_eq!(level_code(f64::NAN), 1);
    for code in [1_u8, 2, 120, 241, 255] {
        assert_eq!(level_code(code_mean_square(code)), code);
    }
}

#[test]
fn a_cell_is_measured_in_twenty_spans_with_its_peak_position() {
    // Stereo, 4410 frames: spans are 220.5 frames, so the boundaries alternate 220/221.
    let frames = 4410;
    let mut cell = vec![0.0_f64; frames * 2];
    for frame in 2205..frames {
        cell[frame * 2] = 0.5;
        cell[frame * 2 + 1] = -0.5;
    }
    cell[3000 * 2 + 1] = -0.9;
    let timing = PairTiming::measure(&cell, 2);
    let levels = timing.levels().unwrap();
    assert!(levels[..10].iter().all(|code| *code == 1));
    assert!(levels[10..].iter().all(|code| *code == 229 || *code == 230));
    assert_eq!(timing.peak_frame(), Some(3000));
    assert!(timing.valid());

    let silent = PairTiming::measure(&[0.0; 4800], 1);
    assert_eq!(silent.levels(), Some(&[1; PAIR_TIMING_BINS]));
    assert_eq!(silent.peak_frame(), None);
    assert!(PairTiming::measure(&[0.1; 19], 1).is_absent());
    assert!(PairTiming::measure(&[0.1; 4801], 2).is_absent());
    assert!(PairTiming::measure(&[0.1; 48], 0).is_absent());
}

#[test]
fn timing_round_trips_and_absent_or_malformed_evidence_stays_absent() {
    let cell: Vec<f64> = (0..4800).map(|n| (n as f64 / 4800.0) * 0.8).collect();
    let timing = PairTiming::measure(&cell, 1);
    let wire = serde_json::to_value(timing).unwrap();
    assert_eq!(wire["level"].as_str().unwrap().len(), PAIR_TIMING_BINS * 2);
    assert_eq!(wire["peak"], 4799);
    assert_eq!(serde_json::from_value::<PairTiming>(wire).unwrap(), timing);

    for malformed in [
        serde_json::json!(null),
        serde_json::json!({"level": ""}),
        serde_json::json!({"level": "zz".repeat(PAIR_TIMING_BINS)}),
        serde_json::json!({"level": "00".repeat(PAIR_TIMING_BINS)}),
        serde_json::json!({"level": "10".repeat(PAIR_TIMING_BINS - 1)}),
        serde_json::json!({"level": format!("{}00", "10".repeat(PAIR_TIMING_BINS - 1))}),
    ] {
        let decoded: PairTiming = serde_json::from_value(malformed).unwrap();
        assert!(decoded.is_absent() && decoded.valid());
        assert_eq!(decoded.levels(), None);
    }
}

#[test]
fn every_complete_session_cell_carries_timing_and_old_points_decode_without_it() {
    for (rate, channels) in [(44_100_u32, 1_usize), (48_000, 2), (96_000, 2)] {
        let layout = if channels == 1 {
            ChannelLayout::mono()
        } else {
            ChannelLayout::stereo()
        };
        let mut session = MeterSession::new_in_epoch(rate, layout, 1).unwrap();
        let samples: Vec<f64> = (0..rate as usize)
            .flat_map(|frame| {
                let level = 0.05 + 0.2 * ((frame / 1777) % 5) as f64;
                let value =
                    level * (frame as f64 * std::f64::consts::TAU * 997.0 / f64::from(rate)).sin();
                std::iter::repeat_n(value, channels)
            })
            .collect();
        assert!(session.push_active_at(
            &samples,
            MeterClockStart {
                position_samples: Some(0),
                epoch: Some(1),
                source: CaptureClockSource::ProjectTimeline,
                ..Default::default()
            },
        ));
        let points = session.time_raw_tail(64);
        assert_eq!(points.len(), 10);
        let span = session.time_source_span();
        for point in &points {
            assert!(point.wire.usable && point.wire.valid(span));
            assert!(point.wire.timing.levels().is_some());
            assert!(point.wire.timing.peak_frame().unwrap() < rate / 10);
            let mut wire = serde_json::to_value(point.wire).unwrap();
            assert!(wire.get("timing").is_some());
            let decoded: crate::meter_session::TimeWirePoint =
                serde_json::from_value(wire.clone()).unwrap();
            assert_eq!(decoded, point.wire);
            wire.as_object_mut().unwrap().remove("timing");
            let old: crate::meter_session::TimeWirePoint = serde_json::from_value(wire).unwrap();
            assert!(old.timing.is_absent() && old.valid(span));
            assert_eq!(
                old.values.map(|v| v.map(f64::to_bits)),
                point.wire.values.map(|v| v.map(f64::to_bits))
            );
            assert!(serde_json::to_value(old).unwrap().get("timing").is_none());
        }
    }
}

#[test]
fn n1800_saturated_spans_cannot_contribute_timing_evidence() {
    for rate in [44100usize, 48000, 88200, 96000, 176400, 192000] {
        let n = rate / 10;
        for amplitude in [0., 1.0e-8, 10_f64.powf(24. / 20.)] {
            let timing = PairTiming::measure(&vec![amplitude; n], 1);
            assert!(timing.valid());
            assert!(timing.levels().unwrap().iter().all(|&v| v == 1 || v == 255));
            assert!(
                timing.alignment_levels().is_none(),
                "all 20 censored, no alignment evidence"
            );
            assert!(timing.alignment_peak_frame(n).is_none());
            let json = serde_json::to_value(timing).unwrap();
            assert_eq!(
                serde_json::from_value::<PairTiming>(json).unwrap(),
                timing,
                "raw wire unchanged"
            );
        }
        let mut pcm = vec![0.; n];
        for (i, x) in pcm.iter_mut().enumerate() {
            if i >= n / 4 && i < n * 3 / 4 {
                *x = 0.125;
            } else if i >= n * 3 / 4 {
                *x = 10.;
            }
        }
        let timing = PairTiming::measure(&pcm, 1);
        let values = timing
            .alignment_levels()
            .expect("interior spans remain usable");
        assert!(values[..5].iter().all(Option::is_none));
        assert!(values[5..15].iter().all(Option::is_some));
        assert!(values[15..].iter().all(Option::is_none));
        assert!(timing.peak_frame().is_some());
        assert!(
            timing.alignment_peak_frame(n).is_none(),
            "peak within clipped span"
        );
    }
}
