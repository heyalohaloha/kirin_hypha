use super::*;

#[test]
fn versioned_json_roundtrip_contains_only_measurement_columns_and_sample_bounds() {
    let mut doc = MeasureDocument {
        schema_version: SCHEMA_VERSION,
        hypha_version: "1.1.60".into(),
        os: "macOS".into(),
        wrapper: Wrapper::Au,
        measured_at_unix_ms: 1,
        daw: "Logic".into(),
        sample_rate_hz: 48_000,
        buffer_frames: 128,
        project_hash: "fixture-hash".into(),
        pre_instance_id: "11111111-1111-4000-8000-000000000001".into(),
        post_instance_id: "11111111-1111-4000-8000-000000000002".into(),
        pair_name: String::new(),
        source: Source::Sound {
            start_sample: 16,
            end_sample_exclusive: 256,
        },
        condition_name: String::new(),
        plan: Plan {
            id: "plan".into(),
            signal: None,
            seed: None,
            levels_dbfs: vec![],
            frequencies_hz: vec![],
            step_frames: vec![],
            sync_prefix: None,
            duration_samples: 240,
            repeats: 3,
            delay_samples: None,
            calibration_id: None,
        },
        results: vec![Metric {
            id: "gain".into(),
            unit: "dB".into(),
            value: None,
            basis: Basis::Raw,
            spread: None,
            state: MeasureState::BelowFloor,
            evidence: None,
            curve: vec![],
        }],
        judgment: None,
    };
    let mut buffer = Vec::new();
    write_local_json(&mut buffer, &doc).unwrap();
    assert_eq!(read_local_json(buffer.as_slice()).unwrap(), doc);
    let mut json: serde_json::Value = serde_json::from_slice(&buffer).unwrap();
    assert_eq!(json["results"][0]["state"], "below_floor");
    assert_eq!(json["source"]["start_sample"], 16);
    assert_eq!(json["pre_instance_id"], doc.pre_instance_id);
    assert_eq!(json["post_instance_id"], doc.post_instance_id);
    let mut legacy_numeric = json.clone();
    legacy_numeric["post_instance_id"] = serde_json::json!(2);
    assert!(serde_json::from_value::<MeasureDocument>(legacy_numeric).is_err());
    let mut bad_project = doc.clone();
    bad_project.project_hash = "/track/session.rpp".into();
    assert!(matches!(
        write_local_json(Vec::new(), &bad_project),
        Err(ExportError::Invalid)
    ));

    assert_eq!(json["source"].as_object().unwrap().len(), 3);
    json["source"]["audio_samples"] = serde_json::json!([0.5, 0.2]);
    assert!(serde_json::from_value::<MeasureDocument>(json).is_err());

    // A partially observed interval cannot be exported as the requested span.
    doc.plan.duration_samples -= 1;
    assert!(matches!(
        write_local_json(Vec::new(), &doc),
        Err(ExportError::Invalid)
    ));
    doc.plan.duration_samples += 1;
    doc.source = Source::Sound {
        start_sample: -120,
        end_sample_exclusive: 120,
    };
    buffer.clear();
    write_local_json(&mut buffer, &doc).unwrap();
    let mut inconsistent: serde_json::Value = serde_json::from_slice(&buffer).unwrap();
    inconsistent["source"]["end_sample_exclusive"] = serde_json::json!(119);
    assert!(matches!(
        read_local_json(serde_json::to_vec(&inconsistent).unwrap().as_slice()),
        Err(ExportError::Invalid)
    ));

    doc.source = Source::Signal;
    doc.plan.signal = Some(SignalKind::Pink);
    assert!(matches!(
        write_local_json(Vec::new(), &doc),
        Err(ExportError::Invalid)
    ));
    doc.plan.seed = Some(0);
    assert!(write_local_json(Vec::new(), &doc).is_ok());
    doc.plan.signal = Some(SignalKind::Sweep);
    buffer.clear();
    write_local_json(&mut buffer, &doc).unwrap();
    let json: serde_json::Value = serde_json::from_slice(&buffer).unwrap();
    assert_eq!(json["source"], serde_json::json!({"mode":"signal"}));
    doc.results[0].state = MeasureState::Varying;
    doc.results[0].spread = Some(0.7);
    doc.results[0].evidence = Some(PlotEvidence::Varying {
        min: -3.1,
        max: -2.4,
    });
    buffer.clear();
    write_local_json(&mut buffer, &doc).unwrap();
    let accepted = read_local_json(buffer.as_slice()).unwrap();
    let summary = accepted.results[0].prepare_curve(48_000).unwrap().summary();
    assert_eq!(
        summary.mark(),
        crate::measure_presentation::Mark::Band {
            min: -3.1,
            max: -2.4
        }
    );
    assert_eq!(summary.tag(), Some("VARYING"));
    assert_eq!(summary.ordinary_line_value(), None);
    let mut contradictory: serde_json::Value = serde_json::from_slice(&buffer).unwrap();
    contradictory["results"][0]["spread"] = serde_json::json!(0.6);
    assert!(matches!(
        read_local_json(serde_json::to_vec(&contradictory).unwrap().as_slice()),
        Err(ExportError::Invalid)
    ));
    doc.results[0].value = Some(0.0); // A nominal value outside the observed bounds is false.

    assert!(matches!(
        write_local_json(Vec::new(), &doc),
        Err(ExportError::Invalid)
    ));
}

#[test]
fn local_read_limits_input_before_parsing_and_rejects_multiple_documents() {
    let input = io::repeat(b' ').take(MAX_LOCAL_JSON_BYTES as u64 + 1);
    assert!(matches!(read_local_json(input), Err(ExportError::TooLarge)));
    assert!(matches!(
        read_local_json(&b"{}{}"[..]),
        Err(ExportError::Json(_))
    ));
}

#[test]
fn stored_curve_retains_evidence_and_never_fills_sparse_or_uncertain_points() {
    use self::MeasureState::*;
    use crate::measure_presentation::Mark;
    let mut metric: Metric = serde_json::from_value(serde_json::json!({
        "id":"response", "unit":"dB", "basis":{"kind":"raw"},
        "value":null, "spread":null, "state":"varying",
        "curve":[
            {"frequency_hz":100,"state":"measured","value":-1.0,"spread":0.0},
            {"frequency_hz":200,"state":"measured","value":1.0,"spread":0.0},
            {"frequency_hz":300,"state":"varying","value":0.0,"spread":2.0},
            {"frequency_hz":400,"state":"measured","value":2.0,"spread":0.01},
            {"frequency_hz":500,"state":"varying","value":null,"spread":2.0,
             "evidence":{"kind":"varying","min":-2.0,"max":0.0}},
            {"frequency_hz":600,"state":"history","value":null,"spread":null,
             "evidence":{"kind":"history","after_silence":-3.0,"after_loud":-5.0}}
        ]
    }))
    .unwrap();
    {
        let curve = metric.prepare_curve(48_000).unwrap();
        assert_eq!(
            curve.ordinary_segments().collect::<Vec<_>>(),
            [[(100.0, -1.0), (200.0, 1.0)]]
        );
        assert_eq!(curve.points()[2].1.mark(), Mark::Gap);
        assert_eq!(curve.points()[2].1.tag(), Some("VARYING"));
        assert_eq!(
            curve.points()[4].1.mark(),
            Mark::Band {
                min: -2.0,
                max: 0.0
            }
        );
        assert_eq!(
            curve.points()[5].1.mark(),
            Mark::History {
                after_silence: -3.0,
                after_loud: -5.0
            }
        );
    }
    assert_eq!(
        serde_json::from_value::<Metric>(serde_json::to_value(&metric).unwrap()).unwrap(),
        metric
    );
    metric.curve[4].spread = Some(3.0);
    assert!(matches!(
        metric.prepare_curve(48_000),
        Err(ExportError::Invalid)
    ));
    metric.curve[4].spread = Some(2.0);
    metric.curve[4].state = History;
    assert!(matches!(
        metric.prepare_curve(48_000),
        Err(ExportError::Invalid)
    ));
    metric.curve[4].state = Varying;
    metric.curve[4].evidence = Some(PlotEvidence::Varying {
        min: 1.0,
        max: -1.0,
    });
    assert!(matches!(
        metric.prepare_curve(48_000),
        Err(ExportError::Invalid)
    ));
}

#[test]
fn harmonic_targets_above_the_capture_nyquist_remain_explicitly_unmeasured() {
    use crate::measure_presentation::Mark;
    let point = |frequency_hz, state, value| PlotPoint {
        frequency_hz,
        state,
        value,
        spread: None,
        evidence: None,
    };
    let mut metric = Metric {
        id: "harmonics".into(),
        unit: "dB".into(),
        value: Some(0.0),
        basis: Basis::Raw,
        spread: None,
        state: MeasureState::Measured,
        evidence: None,
        curve: vec![
            point(0.0, MeasureState::Measured, Some(0.0)),
            point(22_050.0, MeasureState::Measured, Some(-1.0)),
            point(23_000.0, MeasureState::Measured, Some(-9.0)),
        ],
    };
    assert!(metric.prepare_curve(48_000).is_ok());
    assert!(matches!(
        metric.prepare_curve(44_100),
        Err(ExportError::Invalid)
    ));
    metric.curve[2].state = MeasureState::History;
    assert!(matches!(
        metric.prepare_curve(44_100),
        Err(ExportError::Invalid)
    ));
    metric.curve[2].state = MeasureState::OutOfRange;
    assert!(matches!(
        metric.prepare_curve(44_100),
        Err(ExportError::Invalid)
    ));
    metric.curve[2].value = None;
    let curve = metric.prepare_curve(44_100).unwrap();
    assert_eq!(curve.points()[2].1.tag(), Some("OUT OF RANGE"));
    assert_eq!(curve.points()[2].1.mark(), Mark::Missing);
    assert_eq!(
        curve.ordinary_segments().collect::<Vec<_>>(),
        [[(0.0, 0.0), (22_050.0, -1.0)]],
    );
}

#[test]
fn stepped_plan_retains_per_level_durations_instead_of_guessing_from_total() {
    use crate::measure_probe_signal::{LevelStep, Probe, ProbePlan};
    let mut plan = Plan {
        id: "steps".into(),
        signal: Some(SignalKind::Steps),
        seed: None,
        levels_dbfs: vec![-30.0, -12.0],
        frequencies_hz: vec![1000.0],
        step_frames: vec![96, 192],
        sync_prefix: None,
        duration_samples: 288,
        repeats: 3,
        delay_samples: None,
        calibration_id: None,
    };
    let json = serde_json::to_vec(&plan).unwrap();
    let decoded: Plan = serde_json::from_slice(&json).unwrap();
    let restored_steps = decoded.recorded_steps().unwrap();
    let generate = |steps: &[LevelStep]| {
        ProbePlan {
            rate_hz: 48_000,
            seed: 0,
            sync_peak_dbfs: None,
            probe: Probe::Steps { hz: 1000.0, steps },
        }
        .build_offline()
        .unwrap()
    };
    let original = generate(&plan.recorded_steps().unwrap());
    let restored = generate(&restored_steps);
    assert_eq!(
        original
            .samples()
            .iter()
            .map(|n| n.to_bits())
            .collect::<Vec<_>>(),
        restored
            .samples()
            .iter()
            .map(|n| n.to_bits())
            .collect::<Vec<_>>()
    );
    plan.step_frames.swap(0, 1);
    assert_eq!(plan.duration_samples, decoded.duration_samples);
    assert_ne!(
        generate(&plan.recorded_steps().unwrap()).samples(),
        restored.samples()
    );
    assert!(valid_capture_plan(Source::Signal, &plan, 48_000, 128));
    plan.step_frames.pop();
    assert!(plan.recorded_steps().is_none());
    assert!(!valid_capture_plan(Source::Signal, &plan, 48_000, 128));
    plan.signal = Some(SignalKind::Sweep);
    assert!(!valid_capture_plan(Source::Signal, &plan, 48_000, 128));
}

#[test]
fn recorded_sync_prefix_does_not_redefine_the_measured_body() {
    use crate::measure_probe_signal::{Probe, ProbePlan, SYNC_FRAMES};
    let source = Source::Signal;
    let mut plan = Plan {
        id: "pilot-sine".into(),
        signal: Some(SignalKind::Sine),
        seed: None,
        levels_dbfs: vec![-18.0],
        frequencies_hz: vec![1_000.0],
        step_frames: vec![],
        sync_prefix: Some(SyncPrefix {
            frames: SYNC_FRAMES,
            peak_dbfs: -60.0,
        }),
        duration_samples: 960,
        repeats: 3,
        delay_samples: None,
        calibration_id: None,
    };
    let restored: Plan = serde_json::from_slice(&serde_json::to_vec(&plan).unwrap()).unwrap();
    assert!(valid_capture_plan(source, &restored, 48_000, 128));
    let table = ProbePlan {
        rate_hz: 48_000,
        seed: 0,
        sync_peak_dbfs: restored.sync_prefix.map(|prefix| prefix.peak_dbfs),
        probe: Probe::Sine {
            hz: 1000.0,
            frames: 960,
            peak_dbfs: -18.0,
        },
    }
    .build_offline()
    .unwrap();
    assert_eq!(
        restored.sync_prefix.unwrap().frames as usize,
        table.sync_frames()
    );
    assert_eq!(
        restored.duration_samples as usize,
        table.samples().len() - table.sync_frames()
    );
    assert_eq!(
        restored.recorded_capture_frames(),
        Some(table.samples().len() as u64)
    );
    plan.sync_prefix.as_mut().unwrap().frames -= 1;
    assert!(!valid_capture_plan(source, &plan, 48_000, 128));
    plan.sync_prefix.as_mut().unwrap().frames = SYNC_FRAMES;
    plan.duration_samples = u64::MAX;
    assert!(!valid_capture_plan(source, &plan, 48_000, 128));
    plan.duration_samples = 960;
    plan.signal = None;
    assert!(!valid_capture_plan(
        Source::Sound {
            start_sample: 0,
            end_sample_exclusive: 960
        },
        &plan,
        48_000,
        128
    ));
}
