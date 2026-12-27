//! Rows the whole-run test cannot steer: a wide spread, a variation, a floor
//! and no value at all, each checked by the v1 writer and reader.
use super::*;
use kirin_measure::{
    measure_auto_inventory::session::bundle::file::Metric as Auto,
    measure_completed_document::{
        completed_local_document, CompletedLocalMeasurement, CompletedRepeat,
    },
    measure_export::{read_local_json, write_local_json, MeasureDocument, Source, Wrapper},
    measure_result_owner::MeasureRunContext,
};
use std::num::NonZeroU32;

const ALIGNED: Basis = Basis::Aligned { delay_samples: 64. };

fn row(unit: &'static str, value: Option<f64>, spread: Option<f64>, state: MeasureState) -> Auto {
    Auto {
        name: "gain",
        unit,
        value,
        spread,
        range: None,
        basis: "aligned",
        state,
    }
}

fn through_v1(results: Vec<Metric>) -> MeasureDocument {
    let context = MeasureRunContext {
        project_hash: "project".into(),
        pre_instance_id: "pre".into(),
        post_instance_id: "post".into(),
        wrapper: Wrapper::Vst3,
        sample_rate_hz: 48_000,
        buffer_frames: 512,
        source: Source::Signal,
        plan: Plan {
            id: "signal-1".into(),
            signal: Some(SignalKind::Sine),
            seed: Some(1),
            levels_dbfs: vec![-18.],
            frequencies_hz: vec![1000.],
            step_frames: vec![],
            sync_prefix: Some(SyncPrefix {
                frames: SYNC_FRAMES,
                peak_dbfs: -60.,
            }),
            duration_samples: 48_000,
            repeats: 3,
            delay_samples: None,
            calibration_id: None,
        },
    };
    let observed = CompletedLocalMeasurement {
        observed_context: context.clone(),
        observed_points: 1,
        observed_repeats: (1..=3)
            .map(|id| CompletedRepeat {
                capture_id: NonZeroU64::new(id).unwrap(),
                frames: 48_000 + u64::from(SYNC_FRAMES),
            })
            .collect(),
        measured_at_unix_ms: 1_000,
        hypha_version: "1.1.60".into(),
        os: "macos".into(),
        daw: "REAPER".into(),
        pair_name: String::new(),
        condition_name: "STATIC".into(),
        results,
    };
    let document = completed_local_document(context, NonZeroU32::MIN, observed).unwrap();
    let mut bytes = Vec::new();
    write_local_json(&mut bytes, &document).unwrap();
    read_local_json(bytes.as_slice()).unwrap()
}

#[test]
fn a_spread_wider_than_v1_is_written_as_varying_and_kept() {
    for unit in ["dB", "dBFS", "dBTP"] {
        let auto = row(unit, Some(-1.), Some(0.08), MeasureState::Measured);
        let out = v1_row(auto, [-1.03, -0.95], ALIGNED);
        assert_eq!(out.state, MeasureState::Varying, "{unit}");
        assert_eq!(out.value, Some(-1.));
        assert_eq!(
            out.evidence,
            Some(PlotEvidence::Varying {
                min: -1.03,
                max: -0.95
            })
        );
        assert!((out.spread.unwrap() - 0.08).abs() < 1e-9);
        let doc = through_v1(vec![out]);
        assert_eq!(doc.results[0].state, MeasureState::Varying);
    }
}

#[test]
fn a_narrow_spread_and_a_wide_unbounded_unit_stay_measured() {
    for (unit, spread) in [("dB", 0.05), ("LU", 0.1), ("%", 3.), ("ms", 2.)] {
        let auto = row(unit, Some(1.), Some(spread), MeasureState::Measured);
        let out = v1_row(auto, [0.9, 1.1], ALIGNED);
        assert_eq!(out.state, MeasureState::Measured, "{unit}");
        assert_eq!(out.spread, Some(spread));
        through_v1(vec![out]);
    }
}

#[test]
fn a_variation_keeps_its_observed_ends() {
    let mut auto = row("dB", None, Some(3.), MeasureState::Varying);
    auto.range = Some([-2., 1.]);
    let out = v1_row(auto, [0., 0.], ALIGNED);
    assert_eq!(
        out.evidence,
        Some(PlotEvidence::Varying { min: -2., max: 1. })
    );
    assert!(any_value(std::slice::from_ref(&out)));
    through_v1(vec![out]);
}

#[test]
fn a_floor_is_saved_and_nothing_read_is_not() {
    let floor = v1_row(
        row("dB", None, None, MeasureState::BelowFloor),
        [0., 0.],
        ALIGNED,
    );
    assert!(any_value(std::slice::from_ref(&floor)));
    through_v1(vec![floor]);
    for state in [MeasureState::NotMeasured, MeasureState::OutOfRange] {
        let none = v1_row(row("dB", None, None, state), [0., 0.], ALIGNED);
        assert!(!any_value(&[none]));
    }
    let unread = curve("excess", "dBc", ALIGNED, vec![at(1_000., None, 48_000)]);
    assert!(!any_value(&[unread]));
}

#[test]
fn only_readings_with_a_value_and_a_describable_signal_are_readable() {
    let valued = [
        (11, 1),
        (12, 2),
        (13, 7),
        (14, 6),
        (16, 5),
        (17, 6),
        (21, 11),
        (23, 13),
        (25, 15),
        (27, 27),
        (28, 27),
        (32, 32),
        (33, 32),
        (34, 32),
        (35, 32),
        (40, 40),
        (41, 41),
        (42, 42),
    ];
    for (purpose, kind) in valued {
        assert!(readable(purpose, kind), "{purpose} {kind}");
    }
    let empty = [
        (12, 8),
        (19, 9),
        (26, 9),
        (19, 10),
        (21, 12),
        (23, 14),
        (27, 31),
        (32, 36),
        (40, 43),
    ];
    for (purpose, kind) in empty {
        assert!(!readable(purpose, kind), "{purpose} {kind}");
    }
}

#[test]
fn a_frequency_above_nyquist_is_out_of_range_not_a_number() {
    let point = at(30_000., Some(1.), 48_000);
    assert_eq!(point.state, MeasureState::OutOfRange);
    assert_eq!(point.value, None);
}

#[test]
fn the_sweep_plan_does_not_name_the_added_frequencies() {
    let d = Descriptor {
        id: 71,
        seed: 102,
        hz: 0.,
        peak: -18.,
        frames: 48_000,
        repeats: 3,
        wave: 0,
        purpose: 23,
        digest: [0; 32],
    };
    let point = ResultPoint {
        kind: 13,
        ..ResultPoint::default()
    };
    let sweep = plan(&d, 48_000, &point).unwrap();
    assert_eq!(sweep.signal, Some(SignalKind::Sweep));
    assert!(sweep.frequencies_hz.is_empty());
}

#[path = "measure_product_signal_replay_states_tests.rs"]
mod states;
