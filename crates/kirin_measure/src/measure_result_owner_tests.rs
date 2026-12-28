use super::*;
use crate::measure_export::{read_local_json, Basis, Metric, PlotPoint, SCHEMA_VERSION};
use crate::measure_presentation::MeasureState;

pub(super) fn fixture() -> (MeasureRunContext, MeasureDocument) {
    let plan = Plan {
        id: "capture".into(),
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
    };
    let source = Source::Sound {
        start_sample: 16,
        end_sample_exclusive: 256,
    };
    let context = MeasureRunContext {
        project_hash: "fixture-project".into(),
        pre_instance_id: "12345678-1234-4000-8000-000000000001".into(),
        post_instance_id: "12345678-1234-4000-8000-000000000002".into(),
        wrapper: Wrapper::Au,
        sample_rate_hz: 48_000,
        buffer_frames: 128,
        source,
        plan: plan.clone(),
    };
    let point = |frequency_hz, value| PlotPoint {
        frequency_hz,
        value: Some(value),
        spread: Some(0.0),
        state: MeasureState::Measured,
        evidence: None,
    };
    let doc = MeasureDocument {
        schema_version: SCHEMA_VERSION,
        hypha_version: "1.1.60".into(),
        os: "macOS".into(),
        wrapper: context.wrapper,
        measured_at_unix_ms: 1,
        daw: "Logic".into(),
        sample_rate_hz: context.sample_rate_hz,
        buffer_frames: context.buffer_frames,
        project_hash: context.project_hash.clone(),
        pre_instance_id: context.pre_instance_id.clone(),
        post_instance_id: context.post_instance_id.clone(),
        pair_name: "pair".into(),
        source,
        condition_name: String::new(),
        plan,
        results: vec![Metric {
            id: "response".into(),
            unit: "dB".into(),
            value: Some(0.0),
            basis: Basis::Raw,
            spread: Some(0.0),
            state: MeasureState::Measured,
            evidence: None,
            curve: vec![point(100.0, -1.0), point(200.0, 2.0)],
        }],
        judgment: None,
    };
    (context, doc)
}

#[test]
fn only_current_valid_result_reaches_same_view_and_export() {
    let (context, doc) = fixture();
    let mut owner = MeasureResultOwner::new().unwrap();
    let mut other = MeasureResultOwner::new().unwrap();
    let _ = other.begin(context.clone()).unwrap();
    let foreign = other.begin(context.clone()).unwrap();
    let old = owner.begin(context.clone()).unwrap();
    let current = owner.begin(context.clone()).unwrap();
    assert!(!owner.cancel(old));
    for stale in [old, foreign] {
        assert_eq!(
            owner.accept(stale, doc.clone()),
            Err(RejectResult::StaleOrForeignTicket)
        );
    }
    let mut wrong_route = doc.clone();
    wrong_route.buffer_frames = 64;
    assert_eq!(
        owner.accept(current, wrong_route),
        Err(RejectResult::ContextMismatch)
    );
    let mut invalid = doc.clone();
    invalid.results[0].value = Some(f64::INFINITY);
    assert_eq!(
        owner.accept(current, invalid),
        Err(RejectResult::InvalidDocument)
    );
    assert!(owner.result(current).is_none());
    owner.accept(current, doc.clone()).unwrap();
    {
        let accepted = owner.result(current).unwrap();
        let curve = accepted.curve(0).unwrap().unwrap();
        assert_eq!(
            curve.ordinary_segments().collect::<Vec<_>>(),
            [[(100.0, -1.0), (200.0, 2.0)]]
        );
        let mut json = Vec::new();
        accepted.write_local_json(&mut json).unwrap();
        assert_eq!(read_local_json(json.as_slice()).unwrap(), doc);
    }
    assert_eq!(
        owner.accept(current, doc.clone()),
        Err(RejectResult::StaleOrForeignTicket)
    );
    let cancelled = owner.begin(context).unwrap();
    assert!(owner.cancel(cancelled));
    assert_eq!(
        owner.accept(cancelled, doc),
        Err(RejectResult::StaleOrForeignTicket)
    );
    assert!(owner.result(cancelled).is_none());
    assert!(owner.result(current).is_some());
}

#[test]
fn named_curve_and_local_document_agree_even_if_rows_are_reordered() {
    let (context, mut doc) = fixture();
    let mut different = doc.results[0].clone();
    different.id = "second-series".into();
    different.value = Some(42.0);
    doc.results.insert(0, different);

    let mut ambiguous = doc.clone();
    ambiguous.results[0].id = doc.results[1].id.clone();
    let mut owner = MeasureResultOwner::new().unwrap();
    let ticket = owner.begin(context).unwrap();
    assert_eq!(
        owner.accept(ticket, ambiguous.clone()),
        Err(RejectResult::InvalidDocument)
    );
    assert!(owner.result(ticket).is_none());
    assert!(matches!(
        write_local_json(Vec::new(), &ambiguous),
        Err(ExportError::Invalid)
    ));
    let invalid_json = serde_json::to_vec(&ambiguous).unwrap();
    assert!(matches!(
        read_local_json(invalid_json.as_slice()),
        Err(ExportError::Invalid)
    ));

    owner.accept(ticket, doc).unwrap();
    let accepted = owner.result(ticket).unwrap();
    let curve = accepted.curve_by_id("response").unwrap().unwrap();
    assert_eq!(curve.summary().ordinary_line_value(), Some(0.0));
    assert!(accepted.curve_by_id("RESPONSE").unwrap().is_none());
    let mut json = Vec::new();
    accepted.write_local_json(&mut json).unwrap();
    let reopened = read_local_json(json.as_slice()).unwrap();
    assert_eq!(reopened.results[1].id, curve.id);
    assert_eq!(
        reopened.results[1].value,
        curve.summary().ordinary_line_value()
    );
}

#[test]
fn partial_curve_keeps_evaluated_gap_and_unmeasured_position_distinct_on_readback() {
    use crate::measure_presentation::{CurveCoverage, Mark};
    let (context, mut doc) = fixture();
    let points = &mut doc.results[0].curve;
    points[1].state = MeasureState::LowCoherence;
    points[1].value = None;
    points[1].spread = None;
    points.push(PlotPoint {
        frequency_hz: 300.0,
        value: None,
        spread: None,
        state: MeasureState::NotMeasured,
        evidence: None,
    });
    let expected = CurveCoverage {
        planned: 3,
        evaluated: 2,
        drawable: 1,
    };
    let mut owner = MeasureResultOwner::new().unwrap();
    let ticket = owner.begin(context).unwrap();
    owner.accept(ticket, doc).unwrap();
    let accepted = owner.result(ticket).unwrap();
    let curve = accepted.curve_by_id("response").unwrap().unwrap();
    assert_eq!(curve.coverage(), expected);
    assert_eq!(curve.points()[1].1.mark(), Mark::Gap);
    assert_eq!(curve.points()[1].1.tag(), Some("NONLINEAR"));
    assert_eq!(curve.points()[2].1.mark(), Mark::Empty);
    assert_eq!(curve.points()[2].1.tag(), Some("NOT MEASURED"));
    assert_eq!(curve.ordinary_segments().count(), 0);

    let mut json = Vec::new();
    accepted.write_local_json(&mut json).unwrap();
    let reopened = read_local_json(json.as_slice()).unwrap();
    let from_disk = reopened.results[0]
        .prepare_curve(reopened.sample_rate_hz)
        .unwrap();
    assert_eq!(from_disk.coverage(), expected);
    assert_eq!(from_disk.points(), curve.points());
}

#[test]
fn changed_annotation_cannot_arrive_as_new_measurement_or_local_file() {
    let (context, doc) = fixture();
    let mut owner = MeasureResultOwner::new().unwrap();
    let ticket = owner.begin(context).unwrap();
    for summary in [true, false] {
        let mut invalid = doc.clone();
        if summary {
            invalid.results[0].state = MeasureState::Changed;
        } else {
            invalid.results[0].curve[0].state = MeasureState::Changed;
        }
        assert!(invalid.results[0]
            .prepare_curve(invalid.sample_rate_hz)
            .is_err());
        assert_eq!(
            owner.accept(ticket, invalid.clone()),
            Err(RejectResult::InvalidDocument)
        );
        assert!(matches!(
            write_local_json(Vec::new(), &invalid),
            Err(ExportError::Invalid)
        ));
        let json = serde_json::to_vec(&invalid).unwrap();
        assert!(matches!(
            read_local_json(json.as_slice()),
            Err(ExportError::Invalid)
        ));
    }
    assert!(owner.result(ticket).is_none());
    owner.accept(ticket, doc).unwrap();
    assert!(owner.result(ticket).is_some());
}

#[test]
fn pair_identity_uses_the_entire_opaque_id_and_rejects_paths_before_dispatch() {
    let (context, doc) = fixture();
    let mut owner = MeasureResultOwner::new().unwrap();
    let ticket = owner.begin(context.clone()).unwrap();
    let mut malformed = context.clone();
    malformed.post_instance_id = "opaque/../path".into();
    assert!(owner.begin(malformed).is_none());
    let mut wrong_pair = doc.clone();
    wrong_pair.post_instance_id = "12345678-1234-4000-8000-000000000003".into();
    assert_eq!(
        owner.accept(ticket, wrong_pair),
        Err(RejectResult::ContextMismatch)
    );
    owner.accept(ticket, doc.clone()).unwrap();
    assert_eq!(owner.result(ticket).unwrap().document(), &doc);
}

#[test]
fn invalid_capture_plan_does_not_replace_the_valid_pending_request() {
    use crate::measure_export::SignalKind;
    let (context, doc) = fixture();
    let mut owner = MeasureResultOwner::new().unwrap();
    let ticket = owner.begin(context.clone()).unwrap();
    let mut wrong_length = context.clone();
    wrong_length.plan.duration_samples -= 1;
    assert!(owner.begin(wrong_length).is_none());
    let mut wrong_seed = context;
    wrong_seed.source = Source::Signal;
    wrong_seed.plan.signal = Some(SignalKind::Pink);
    assert!(owner.begin(wrong_seed).is_none());
    let mut invalid_result = doc.clone();
    invalid_result.plan.duration_samples = u64::MAX;
    assert_eq!(
        owner.accept(ticket, invalid_result),
        Err(RejectResult::ContextMismatch)
    );
    owner.accept(ticket, doc.clone()).unwrap();
    assert_eq!(owner.result(ticket).unwrap().document(), &doc);
}

#[test]
fn uncalibrated_absolute_level_cannot_appear_in_new_results_or_local_json() {
    use crate::measure_presentation::Mark;
    let (mut context, mut doc) = fixture();
    doc.results[0].unit = "dBu".into();
    let mut owner = MeasureResultOwner::new().unwrap();
    let ticket = owner.begin(context.clone()).unwrap();
    assert_eq!(
        owner.accept(ticket, doc.clone()),
        Err(RejectResult::InvalidDocument)
    );
    assert!(matches!(
        write_local_json(Vec::new(), &doc),
        Err(ExportError::Invalid)
    ));
    let bytes = serde_json::to_vec(&doc).unwrap();
    assert!(matches!(
        read_local_json(bytes.as_slice()),
        Err(ExportError::Invalid)
    ));

    let mut missing = doc.clone();
    let metric = &mut missing.results[0];
    metric.state = MeasureState::Uncalibrated;
    metric.value = None;
    metric.spread = None;
    for point in &mut metric.curve {
        point.state = MeasureState::Uncalibrated;
        point.value = None;
        point.spread = None;
    }
    owner.accept(ticket, missing.clone()).unwrap();
    let accepted = owner.result(ticket).unwrap();
    let curve = accepted.curve_by_id("response").unwrap().unwrap();
    assert_eq!(curve.summary().mark(), Mark::Missing);
    assert_eq!(curve.summary().tag(), Some("UNCALIBRATED"));
    let mut bytes = Vec::new();
    accepted.write_local_json(&mut bytes).unwrap();
    assert_eq!(read_local_json(bytes.as_slice()).unwrap(), missing);

    context.plan.calibration_id = Some("hardware-calibration-1".into());
    doc.plan.calibration_id = context.plan.calibration_id.clone();
    let calibrated = owner.begin(context).unwrap();
    owner.accept(calibrated, doc.clone()).unwrap();
    assert_eq!(owner.result(calibrated).unwrap().document(), &doc);
}

#[test]
fn excessive_declared_spread_does_not_draw_or_round_trip_as_measured() {
    for (unit, limit) in [("dB", 0.05), ("°", 0.5), ("samples", 1.0)] {
        let (context, mut doc) = fixture();
        let mut owner = MeasureResultOwner::new().unwrap();
        let ticket = owner.begin(context).unwrap();
        doc.results[0].unit = unit.into();
        doc.results[0].spread = Some(limit);
        let mut invalid = doc.clone();
        invalid.results[0].spread = Some(limit * 2.0);
        assert!(invalid.results[0]
            .prepare_curve(invalid.sample_rate_hz)
            .is_err());
        assert_eq!(
            owner.accept(ticket, invalid),
            Err(RejectResult::InvalidDocument)
        );

        let mut invalid = doc.clone();
        invalid.results[0].curve[0].spread = Some(limit * 2.0);
        assert!(matches!(
            write_local_json(Vec::new(), &invalid),
            Err(ExportError::Invalid)
        ));
        let bytes = serde_json::to_vec(&invalid).unwrap();
        assert!(matches!(
            read_local_json(bytes.as_slice()),
            Err(ExportError::Invalid)
        ));

        doc.results[0].curve[0].spread = Some(limit);
        owner.accept(ticket, doc).unwrap();
        assert!(owner
            .result(ticket)
            .unwrap()
            .curve(0)
            .unwrap()
            .unwrap()
            .points()[0]
            .1
            .ordinary_line_value()
            .is_some());
    }
}

#[test]
fn local_document_rejects_audio_payload_hidden_in_measurement_basis() {
    let (_, mut doc) = fixture();
    for basis in [
        Basis::Raw,
        Basis::Aligned {
            delay_samples: 0.25,
        },
        Basis::Matched { gain_db: -2.0 },
    ] {
        doc.results[0].basis = basis;
        let mut bytes = Vec::new();
        write_local_json(&mut bytes, &doc).unwrap();
        assert_eq!(read_local_json(bytes.as_slice()).unwrap(), doc);
        let mut contaminated: serde_json::Value = serde_json::from_slice(&bytes).unwrap();
        contaminated["results"][0]["basis"]["audio_samples"] = serde_json::json!([0.2, 0.5, -0.25]);
        assert!(matches!(
            read_local_json(serde_json::to_vec(&contaminated).unwrap().as_slice()),
            Err(ExportError::Json(_))
        ));
    }
}

#[test]
fn signal_source_accepts_only_its_tag_and_no_payload() {
    let (_, mut doc) = fixture();
    doc.source = Source::Signal;
    doc.plan.signal = Some(crate::measure_export::SignalKind::Sine);
    let mut bytes = Vec::new();
    write_local_json(&mut bytes, &doc).unwrap();
    assert_eq!(read_local_json(bytes.as_slice()).unwrap(), doc);
    let mut json: serde_json::Value = serde_json::from_slice(&bytes).unwrap();
    assert_eq!(json["source"], serde_json::json!({"mode": "signal"}));
    json["source"]["audio_samples"] = serde_json::json!([0.2, 0.5]);
    assert!(matches!(
        read_local_json(serde_json::to_vec(&json).unwrap().as_slice()),
        Err(ExportError::Json(_))
    ));
}
