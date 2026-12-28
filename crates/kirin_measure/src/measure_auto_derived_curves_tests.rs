use super::super::{Bin, Cell, Id, Observation, RunContext, State};
use super::*;
use crate::{
    measure_auto_inventory::session::{CaptureProof, Family, PointId},
    measure_export::{Plan, SignalKind, Source, Wrapper},
    measure_probe_signal::program::resolve_cell,
    measure_result_owner::{MeasureResultOwner, MeasureRunContext},
};
use std::collections::BTreeMap;

fn id(n: u64) -> Id {
    Id::new(n).unwrap()
}
fn part_and_report() -> (Part, Receipt) {
    let mut producer = MeasureResultOwner::new().unwrap();
    let ticket = producer
        .begin(MeasureRunContext {
            project_hash: "fixture-project".into(),
            pre_instance_id: "fixture-pre".into(),
            post_instance_id: "fixture-post".into(),
            wrapper: Wrapper::Au,
            sample_rate_hz: 48000,
            buffer_frames: 256,
            source: Source::Signal,
            plan: Plan {
                id: "fixture".into(),
                signal: Some(SignalKind::Sweep),
                seed: None,
                levels_dbfs: vec![-60.],
                frequencies_hz: vec![],
                step_frames: vec![],
                sync_prefix: None,
                duration_samples: 9600,
                repeats: 1,
                delay_samples: None,
                calibration_id: None,
            },
        })
        .unwrap();
    let context = RunContext {
        ticket,
        run: id(8),
        pair_epoch: id(2),
        host: "synthetic-host".into(),
        hypha_version: "1.1.60".into(),
        project_hash: "fixture-project".into(),
        pre_instance_id: "fixture-pre".into(),
        post_instance_id: "fixture-post".into(),
        os: "fixture-os".into(),
        daw_version: "fixture-version".into(),
        wrapper: Wrapper::Au,
        sample_rate: 48000,
        buffer_frames: 256,
        block_frames: None,
        calibration: None,
        delay_samples: 4.,
        resumed_runs: Vec::new(),
    };
    let c = Cell::Single(Family::Harmonics18);
    let recipe = resolve_cell(c, 48_000, id(91), 8, 0.).unwrap().recipe;
    let digest = recipe.program_digest;
    let evidence = (1..=3)
        .map(|n| CaptureProof {
            point: PointId {
                run: id(8),
                ordinal: 1,
            },
            plan: id(91),
            digest,
            receipt: id(n),
            first: (n as i64 - 1) * recipe.frames.get() as i64,
            clock: id(24),
            epoch: id(31),
            frames: recipe.frames,
        })
        .collect();
    let o = Observation {
        recipe,
        evidence,
        receipts: vec![id(1), id(2), id(3)],
        values: vec![0.; 3],
        history: None,
    };
    let p = Part {
        trial_run: 0,
        context,
        first: 0,
        planned: 0,
        added: vec![c],
        completed: BTreeMap::from([(1, o)]),
        unavailable: BTreeMap::new(),
        finished: true,
        derived: vec![],
    };
    let r = Receipt {
        session: 8,
        ordinal: 1,
        plan_id: 91,
        pair_epoch: 2,
        stage_run: 4,
        last_take: 3,
        digest,
        measured: 1,
        missing: 0,
        total: 1,
        finished: true,
        kind: 27,
        qualifier: 1,
        limited_floor: false,
        lag_samples: vec![4.; 3],
        sweep_alignment_samples: None,
        metrics: vec![],
    };
    (p, r)
}
fn curve(trial: u64, size: usize) -> Curve {
    Curve {
        row: None,
        ordinal: 1,
        plan_id: 91,
        trial,
        reference: "PRE / POST".into(),
        band: "WAVESHAPING 1 kHz".into(),
        unit: "FS".into(),
        delta_unit: None,
        axis: "sample",
        basis: "aligned",
        bins: (0..size)
            .map(|x| Bin {
                x: x as f64,
                pre: Some(0.125),
                post: Some(0.125),
                delta: None,
                low: None,
                high: None,
                state: State::Measured,
                reason: String::new(),
            })
            .collect(),
    }
}
#[test]
fn existing_export_keeps_ordinary_data_and_never_takes_a_wrong_receipt_or_over_budget() {
    for (trial, size, count) in [(3, 49, 1), (4, 49, 0), (3, 257, 0), (3, 0, 0)] {
        let (part, report) = part_and_report();
        let mut journal = part.begin().unwrap();
        assert!(journal
            .append(part.with_result_curves(vec![curve(trial, size)]), report)
            .is_some());
        let out = journal.export("fixture only", 1, &[]).unwrap();
        let data: serde_json::Value = serde_json::from_slice(&out.json).unwrap();
        assert_eq!(data["curves"].as_array().unwrap().len(), count);
        assert_eq!(data["completed"].as_object().unwrap().len(), 1);
        if count == 1 {
            assert_eq!(data["curves"][0]["trial"].as_u64(), Some(3));
            assert_eq!(data["curves"][0]["bins"][0]["pre"].as_f64(), Some(0.125));
            assert!(out.csv.contains(",plot,FS,"));
        }
    }
}

#[test]
fn csv_plot_preserves_missing_reason_in_one_field() {
    let (part, report) = part_and_report();
    let mut journal = part.begin().unwrap();
    let mut c = curve(3, 3);
    let reason = "No return, \"quoted\"\r\nnext";
    c.bins[1].pre = None;
    c.bins[1].post = None;
    c.bins[1].state = State::NotMeasured;
    c.bins[1].reason = reason.into();
    assert!(journal
        .append(part.with_result_curves(vec![c]), report)
        .is_some());
    let out = journal.export("fixture reason", 1, &[]).unwrap();
    let data: serde_json::Value = serde_json::from_slice(&out.json).unwrap();
    let bins = data["curves"][0]["bins"].as_array().unwrap();
    assert_eq!(bins[1]["reason"], reason);
    assert!(bins[1]["post"].is_null());
    assert_eq!(bins[0]["post"].as_f64(), Some(0.125));
    assert!(out.csv.contains(",plot,FS,"));
    assert!(out.csv.contains(",\"No return, \"\"quoted\"\"\r\nnext\","));
    // The following ordinary plot row remains a separate record with its value.
    assert!(out.csv.contains(",2,0.125,0.125,"));
}

#[test]
fn history_delta_roundtrips_same_evidence_without_a_new_csv_column() {
    use super::super::Metric;
    use crate::measure_export::{PlotEvidence, PlotPoint};
    for state in [
        State::History,
        State::Measured,
        State::Varying,
        State::NotMeasured,
    ] {
        for delta in [-1.125_f64, 0., 2.375] {
            let (mut part, mut report) = part_and_report();
            let c = Cell::HistoryStatic(-1800);
            let o = part.completed.get_mut(&1).unwrap();
            o.recipe = resolve_cell(c, 48_000, id(91), 8, 0.).unwrap().recipe;
            o.receipts = (1..=6).map(id).collect();
            o.values = vec![0., 0., 0., delta, delta, delta];
            o.evidence = (1..=6)
                .map(|n| CaptureProof {
                    point: PointId {
                        run: id(8),
                        ordinal: 1,
                    },
                    plan: id(91),
                    digest: o.recipe.program_digest,
                    receipt: id(n),
                    first: (n as i64 - 1) * o.recipe.frames.get() as i64,
                    clock: id(24),
                    epoch: id(31),
                    frames: o.recipe.frames,
                })
                .collect();
            let history = state == State::History;
            let value = (state == State::Measured).then_some(0.);
            let range = (state == State::Varying).then_some([delta.min(0.), delta.max(0.)]);
            o.history = Some(PlotPoint {
                frequency_hz: o.recipe.actual_hz,
                value,
                state,
                spread: None,
                evidence: if history {
                    Some(PlotEvidence::History {
                        after_silence: 0.,
                        after_loud: delta,
                    })
                } else {
                    range.map(|[min, max]| PlotEvidence::Varying { min, max })
                },
            });
            part.added = vec![c];
            report.kind = 15;
            report.digest = o.recipe.program_digest;
            report.last_take = 6;
            report.lag_samples = vec![4.; 6];
            report.metrics = vec![Metric {
                name: "history",
                unit: "dB",
                value,
                spread: (state != State::NotMeasured).then_some(delta.abs()),
                range,
                basis: "aligned",
                state,
            }];
            let mut journal = part.begin().unwrap();
            journal.append(part, report).unwrap();
            let out = journal.export("TEST ONLY", 1, &[]).unwrap();
            let json: serde_json::Value = serde_json::from_slice(&out.json).unwrap();
            let mut lines = out.csv.lines();
            let header: Vec<_> = lines.next().unwrap().split(',').collect();
            assert_eq!(header.len(), 26);
            let row = lines
                .map(|line| line.split(',').collect::<Vec<_>>())
                .find(|v| v.get(9) == Some(&"history"))
                .unwrap();
            assert_eq!(row.len(), header.len());
            if history {
                let e = &json["completed"]["1"]["history"]["evidence"];
                let observed =
                    e["after_loud"].as_f64().unwrap() - e["after_silence"].as_f64().unwrap();
                assert_eq!(observed.to_bits(), delta.to_bits());
                assert_eq!(
                    row[18].parse::<f64>().unwrap().to_bits(),
                    observed.to_bits()
                );
                assert_eq!(row[22], "dB");
                assert_eq!(row[11], "");
            } else {
                assert_eq!(row[18], "");
                assert_eq!(row[22], "");
            }
        }
    }
}

#[test]
fn only_the_unsettled_static_gap_keeps_its_numeric_range_without_a_value() {
    use super::super::Metric;
    for (kind, qualifier, state, reason, lo, hi, allow) in [
        (
            18,
            1,
            State::NotMeasured,
            "UNSETTLED",
            -50.25,
            -32.125,
            true,
        ),
        (18, 1, State::NotMeasured, "UNSETTLED", -0.0, 0.0, true),
        (18, 1, State::Measured, "UNSETTLED", -50.25, -32.125, false),
        (18, 1, State::History, "UNSETTLED", -50.25, -32.125, false),
        (18, 1, State::Varying, "UNSETTLED", -50.25, -32.125, false),
        (
            18,
            2,
            State::NotMeasured,
            "UNSETTLED",
            -50.25,
            -32.125,
            false,
        ),
        (
            18,
            1,
            State::NotMeasured,
            "NO QUIET REFERENCE",
            -50.25,
            -32.125,
            false,
        ),
        (
            31,
            1,
            State::NotMeasured,
            "UNSETTLED",
            -50.25,
            -32.125,
            false,
        ),
        (18, 1, State::NotMeasured, "UNSETTLED", -12., -13., false),
        (
            18,
            1,
            State::NotMeasured,
            "UNSETTLED",
            f64::NAN,
            -13.,
            false,
        ),
    ] {
        let (mut part, mut receipt) = part_and_report();
        let cell = Cell::Static(-1800);
        let recipe = resolve_cell(cell, 48000, id(91), 8, 0.).unwrap().recipe;
        part.added = vec![cell];
        part.completed.clear();
        part.unavailable.insert(1, reason.into());
        receipt.digest = recipe.program_digest;
        receipt.kind = kind;
        receipt.qualifier = qualifier;
        receipt.measured = 0;
        receipt.missing = 1;
        receipt.metrics = vec![Metric {
            name: "unsettled_input_range",
            unit: "dBFS",
            value: (state == State::Measured).then_some(lo),
            spread: None,
            range: Some([lo, hi]),
            basis: "unsettled",
            state,
        }];
        let mut journal = part.begin().unwrap();
        assert_eq!(journal.append(part, receipt).is_some(), allow);
        if !allow {
            continue;
        }
        let out = journal.export("TEST ONLY", 1, &[]).unwrap();
        let json: serde_json::Value = serde_json::from_slice(&out.json).unwrap();
        assert_eq!(json["states"][0], "not_measured");
        assert_eq!(json["unavailable"]["1"], "UNSETTLED");
        let metric = &json["reports"]["1"]["metrics"][0];
        assert!(metric["value"].is_null());
        let mut lines = out.csv.lines();
        assert_eq!(lines.next().unwrap().split(',').count(), 26);
        let row: Vec<_> = lines.next().unwrap().split(',').collect();
        assert_eq!(row.len(), 26);
        assert_eq!(row[8], "not_measured");
        assert_eq!(row[11], "");
        assert_eq!(row[24], "UNSETTLED");
        for (i, expected) in [lo, hi].into_iter().enumerate() {
            assert_eq!(
                metric["range"][i].as_f64().unwrap().to_bits(),
                expected.to_bits()
            );
            assert_eq!(
                row[19 + i].parse::<f64>().unwrap().to_bits(),
                expected.to_bits()
            );
        }
    }
}
