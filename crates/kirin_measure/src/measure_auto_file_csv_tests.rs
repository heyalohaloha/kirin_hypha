//! Every AUTO CSV row kind, with delimiters in every text field, read by a strict reader.
use super::super::super::Family;
use super::*;
use crate::measure_export::{Plan, PlotEvidence, PlotPoint, SignalKind, Source, Wrapper};
use crate::measure_probe_signal::program::resolve_cell;
use crate::measure_result_owner::{MeasureResultOwner, MeasureRunContext};

// RFC 4180 with no allowance: CRLF records, whole-field quoting, doubled inner quotes.
fn strict(csv: &str) -> Vec<Vec<String>> {
    let mut rows = vec![];
    let mut row = vec![];
    let mut chars = csv.chars().peekable();
    while chars.peek().is_some() {
        let mut field = String::new();
        if chars.next_if_eq(&'"').is_some() {
            loop {
                match chars.next().expect("unclosed quote") {
                    '"' if chars.next_if_eq(&'"').is_some() => field.push('"'),
                    '"' => break,
                    c => field.push(c),
                }
            }
        } else {
            while let Some(c) = chars.next_if(|c| !matches!(c, ',' | '\r' | '\n')) {
                assert_ne!(c, '"', "quote inside a bare field");
                field.push(c);
            }
        }
        row.push(field);
        match chars.next() {
            Some(',') => {}
            Some('\r') => {
                assert_eq!(chars.next(), Some('\n'));
                rows.push(std::mem::take(&mut row));
            }
            other => panic!("field not ended: {other:?}"),
        }
    }
    assert!(row.is_empty(), "last record not ended");
    rows
}

const METRIC: &str = "metric, \"named\"";
const UNIT: &str = "dB, rel";
const BASIS: &str = "what the high tone alone had taken away; three takes within 0.1 dB, \"each\"";
const REASON: &str = "no quiet reference, \"held\"\r\nsecond line";
const CURVE_TEXT: &str = "a,\"b\"";

fn id(x: u64) -> Id {
    Id::new(x).unwrap()
}

fn context() -> RunContext {
    let source = MeasureRunContext {
        project_hash: "fixture-project".into(),
        pre_instance_id: "fixture-pre".into(),
        post_instance_id: "fixture-post".into(),
        wrapper: Wrapper::Vst3,
        sample_rate_hz: 48000,
        buffer_frames: 128,
        source: Source::Signal,
        plan: Plan {
            id: "safety-91".into(),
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
    };
    let ticket = MeasureResultOwner::new()
        .unwrap()
        .begin(source.clone())
        .unwrap();
    RunContext {
        ticket,
        run: id(21),
        pair_epoch: id(101),
        project_hash: source.project_hash,
        pre_instance_id: source.pre_instance_id,
        post_instance_id: source.post_instance_id,
        os: "test-os".into(),
        daw_version: "test-version".into(),
        host: "test-host".into(),
        hypha_version: "1.1.60".into(),
        wrapper: source.wrapper,
        sample_rate: source.sample_rate_hz,
        buffer_frames: source.buffer_frames,
        block_frames: None,
        calibration: None,
        delay_samples: 4.,
        resumed_runs: vec![resumed::ResumedRun {
            run: id(20),
            pair_epoch: id(100),
        }],
    }
}

fn observation(cell: Cell, values: usize) -> Observation {
    // The encoder reads only these recipe fields; some families (load) have no signal of their own.
    let mut recipe = resolve_cell(Cell::Gain(34, -1200), 48000, id(91), 21, 0.)
        .unwrap()
        .recipe;
    recipe.cell = cell;
    Observation {
        recipe,
        receipts: (0..values).map(|i| id(500 + i as u64)).collect(),
        evidence: vec![],
        values: vec![1.5; values],
        history: None,
    }
}

fn report(ordinal: u32, kind: u32, qualifier: u32, metric: &'static str) -> Receipt {
    Receipt {
        session: 21,
        ordinal,
        plan_id: 91,
        pair_epoch: 101,
        stage_run: 1,
        last_take: 700,
        digest: [0; 32],
        measured: 1,
        missing: 1,
        total: 9,
        finished: true,
        kind,
        qualifier,
        limited_floor: true,
        lag_samples: vec![],
        sweep_alignment_samples: None,
        metrics: vec![Metric {
            name: metric,
            unit: UNIT,
            value: Some(-1.5),
            spread: Some(0.25),
            range: Some([-2., -1.]),
            basis: BASIS,
            state: State::History,
        }],
    }
}

#[test]
fn every_row_kind_keeps_the_header_column_count() {
    let context = context();
    let cells = [
        Cell::Single(Family::Cpu),
        Cell::Single(Family::NoiseFloor),
        Cell::Gain(34, -1200),
        Cell::Single(Family::Sweep),
        Cell::Single(Family::Harmonics18),
    ];
    let mut completed = BTreeMap::new();
    completed.insert(1, observation(cells[0], 5));
    completed.insert(2, observation(cells[1], 3));
    let mut history = observation(cells[2], 3);
    history.history = Some(PlotPoint {
        frequency_hz: 1000.,
        value: None,
        spread: None,
        state: State::History,
        evidence: Some(PlotEvidence::History {
            after_silence: -1.,
            after_loud: -3.,
        }),
    });
    completed.insert(3, history);
    let mut unavailable = BTreeMap::new();
    unavailable.insert(4, REASON.to_owned());
    unavailable.insert(5, moving_tail_reason(-1.25).unwrap());
    let mut reports = BTreeMap::new();
    reports.insert(1, report(1, 10, 0, METRIC));
    reports.insert(2, report(2, 29, 3, METRIC));
    reports.insert(3, report(3, 15, 0, "history"));
    reports.insert(5, report(5, 18, 3, METRIC));
    let end = EndNote {
        code: "cause,\"x\"".into(),
        item: 4,
        seconds: 7,
        widest_callback_ms: Some(640),
    };
    let curve = Curve {
        row: Some(1.),
        ordinal: 3,
        plan_id: 91,
        trial: 502,
        reference: "RAW".into(),
        band: "FULL".into(),
        unit: CURVE_TEXT.into(),
        delta_unit: Some(CURVE_TEXT.into()),
        axis: CURVE_TEXT,
        basis: BASIS,
        bins: vec![Bin {
            x: 1000.,
            pre: None,
            post: None,
            delta: None,
            low: None,
            high: None,
            state: State::NotMeasured,
            reason: REASON.into(),
        }],
    };
    let data = encode(
        Snapshot {
            schema: "hypha.auto.v2",
            context: &context,
            plan: &cells,
            completed: &completed,
            unavailable: &unavailable,
            stopped: true,
            end: Some(&end),
        },
        "pair, \"name\"",
        1,
        &reports,
        &[&curve],
        &[],
    )
    .unwrap();
    let rows = strict(&data.csv);
    let columns = rows[0].len();
    assert_eq!(columns, 26);
    assert!(rows.iter().all(|row| row.len() == columns), "{}", data.csv);
    let kinds: std::collections::BTreeSet<_> = rows[1..]
        .iter()
        .map(|row| (row[8].as_str(), row[9].as_str()))
        .collect();
    for kind in [
        ("control", "resumed_runs"),
        ("control", "end_cause_cause,\"x\""),
        ("control", "end_widest_callback"),
        ("history", "median"),
        ("history", "history"),
        ("below_floor", "quiet"),
        ("history", "capture_gain"),
        ("verified_digital_zero", "control"),
        ("history", METRIC),
        ("not_measured", ""),
        ("not_measured", "tail_gain_100ms"),
        ("not_measured", "plot"),
    ] {
        assert!(
            kinds.iter().any(|(_, m)| *m == kind.1),
            "missing row kind {kind:?}: {kinds:?}"
        );
    }
    let metric = rows.iter().find(|r| r[9] == METRIC).unwrap();
    assert_eq!((metric[10].as_str(), metric[13].as_str()), (UNIT, BASIS));
    let plot = rows.iter().find(|r| r[9] == "plot").unwrap();
    assert_eq!(&plot[21..25], &[CURVE_TEXT, CURVE_TEXT, "1", REASON]);
    assert_eq!(plot[25], "L", "channel read past quoted fields");
    // Bytes without a delimiter are written bare, as before.
    assert!(data.csv.contains(",control,resumed_runs,count,1,"));
}

#[path = "measure_auto_file_added_tests.rs"]
mod added_tests;
