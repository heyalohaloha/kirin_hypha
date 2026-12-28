use super::*;
fn labels(p: &ResultPoint) -> Vec<Metric> {
    metrics(p)
        .into_iter()
        .filter(|m| m.name.starts_with("compressor_"))
        .collect()
}
#[test]
fn only_the_accepted_current_grid_and_timing_rows_have_estimates() {
    let mut p = ResultPoint {
        kind: 12,
        peak: 0.,
        measured_input: 0.,
        ..Default::default()
    };
    assert!(labels(&p).is_empty());
    p.levels[1] = [-18., 4., 0., 0., 3.];
    let rows = labels(&p);
    assert_eq!(
        rows.iter().map(|m| m.value).collect::<Vec<_>>(),
        [Some(-18.), Some(4.), None]
    );
    p.peak = -3.;
    assert!(labels(&p).is_empty());
    p.peak = 0.;
    p.levels[1][4] = 1.;
    assert!(labels(&p).iter().all(|m| m.value.is_none()));
    p.levels[2][3] = 1.;
    assert!(labels(&p).is_empty());
    let mut q = ResultPoint {
        kind: 21,
        ..Default::default()
    };
    q.levels = [
        [49., 109., 99., 210., 0.],
        [50., 110., 100., 220., 7.],
        [51., 111., 101., 225., 0.],
    ];
    q.qualifier = 1;
    let times = labels(&q);
    assert_eq!(
        times.iter().map(|m| m.value).collect::<Vec<_>>(),
        [None, Some(100.)]
    );
    q.levels[1][4] = 3.;
    assert!(labels(&q).is_empty());
}

#[test]
fn ordinary_auto_journal_exports_same_run_static_estimate_without_rewriting_other_results() {
    use kirin_measure::{
        measure_auto_grid::GridGainTake,
        measure_auto_inventory::session::{
            begin_auto, bundle::file::Cursor, Advance, AutoPlan, CaptureProof, Cell, Family,
            ObservedMetrics, RunContext,
        },
        measure_export::{Plan, SignalKind, Source, Wrapper},
        measure_probe_signal::program::resolve_cell,
        measure_result_owner::{MeasureResultOwner, MeasureRunContext},
    };
    use std::num::NonZeroU64;
    let id = |n| NonZeroU64::new(n).unwrap();
    let mut owner = MeasureResultOwner::new().unwrap();
    let ticket = owner
        .begin(MeasureRunContext {
            project_hash: "fixture-project".into(),
            pre_instance_id: "fixture-pre".into(),
            post_instance_id: "fixture-post".into(),
            wrapper: Wrapper::Au,
            sample_rate_hz: 48000,
            buffer_frames: 256,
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
    let mut session = begin_auto(context, AutoPlan::Quick).unwrap();
    let mut collect = super::super::super::auto::begin::Compressor::default();
    let mut cursor = Cursor::default();
    let mut old_cursor = Cursor::default();
    let mut journal = None;
    let mut old = None;
    let mut count = 0;
    let mut pos = 0;
    while let Some(cell) = session.next_cell() {
        if !matches!(
            cell,
            Cell::Single(Family::Safety | Family::Sync) | Cell::Static(..)
        ) {
            assert_eq!(
                session.unavailable_before_prepare(cell, "unobserved fixture".into()),
                Advance::More
            );
            continue;
        }
        let recipe = resolve_cell(cell, 48000, id(91), 8, 0.).unwrap().recipe;
        let pt = session.next_recipe(recipe.clone()).unwrap();
        let level = f64::from(recipe.level_cdbfs) / 100.;
        let gain = if matches!(cell, Cell::Static(..)) {
            -0.75 * (level + 18.).max(0.)
        } else {
            0.
        };
        let mut takes = vec![];
        let mut evidence = vec![];
        for _ in 0..cell.repeats() {
            count += 1;
            takes.push(GridGainTake {
                receipt: id(count),
                gain_db: gain,
            });
            evidence.push(CaptureProof {
                point: pt.point,
                plan: id(91),
                digest: recipe.program_digest,
                receipt: id(count),
                first: pos,
                clock: id(24),
                epoch: id(31),
                frames: recipe.frames,
            });
            pos += recipe.frames.get() as i64;
        }
        let ordinal = pt.point.ordinal;
        assert_eq!(
            session.accept(ObservedMetrics {
                owner: ticket,
                ticket: pt,
                qualified: true,
                takes,
                evidence
            }),
            Advance::More
        );
        let (measured, total) = session.counts();
        let mut row = ResultPoint {
            kind: if matches!(cell, Cell::Static(..)) {
                12
            } else {
                1
            },
            session: 8,
            generation: 2,
            run: 4,
            plan: 91,
            receipt: count,
            ordinal,
            digest: recipe.program_digest,
            measured: measured as u32,
            missing: ordinal - measured as u32,
            total: total as u32,
            value: gain,
            peak: level,
            measured_input: level,
            ..Default::default()
        };
        let baseline = old_cursor.collect(&session).unwrap();
        if old.is_none() {
            old = baseline.begin();
        }
        let (part, report) = *packet(baseline, &row, vec![4.; cell.repeats()], None, Vec::new());
        old.as_mut().unwrap().append(part, report).unwrap();
        collect.accept(&mut row);
        let part = cursor.collect(&session).unwrap();
        if journal.is_none() {
            journal = part.begin();
        }
        let (part, report) = *packet(part, &row, vec![4.; cell.repeats()], None, Vec::new());
        journal.as_mut().unwrap().append(part, report).unwrap();
        if cell == Cell::Static(0) {
            break;
        }
    }
    let saved = journal
        .unwrap()
        .export("Fixture ordinary AUTO static", 1, &[])
        .unwrap();
    let baseline = old
        .unwrap()
        .export("Fixture ordinary AUTO static", 1, &[])
        .unwrap();
    let after: serde_json::Value = serde_json::from_slice(&saved.json).unwrap();
    let before: serde_json::Value = serde_json::from_slice(&baseline.json).unwrap();
    for key in [
        "completed",
        "unavailable",
        "schema",
        "plan",
        "curves",
        "stopped",
    ] {
        assert_eq!(after[key], before[key], "{key}");
    }
    assert!(!baseline.csv.contains("compressor_threshold"));
    assert!(saved.csv.contains(",compressor_threshold,dBFS,-18,"));
    assert!(saved.csv.contains(",compressor_ratio,:1,4,"));
    assert!(saved.csv.contains(",compressor_knee,dB,,"));
}
