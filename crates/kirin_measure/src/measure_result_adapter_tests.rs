use super::super::tests::fixture;
use super::*;
use crate::measure_export::read_local_json;

#[test]
fn stale_completion_or_failure_cannot_replace_active_presentation() {
    let (context, doc) = fixture();
    let complete = |ticket| WorkerEvent::Complete {
        ticket,
        document: Box::new(doc.clone()),
    };
    let mut adapter = MeasureResultAdapter::new().unwrap();
    assert_eq!(adapter.state(), RunState::Idle);
    let first = adapter.begin(context.clone()).unwrap();
    assert_eq!(adapter.deliver(complete(first)), Update::Applied);
    assert!(adapter.current_result().is_some());
    let second = adapter.begin(context.clone()).unwrap();
    assert_eq!(adapter.state(), RunState::Pending(second));
    assert!(adapter.current_result().is_none());
    assert_eq!(adapter.deliver(complete(first)), Update::Stale);
    assert_eq!(
        adapter.deliver(WorkerEvent::Failed {
            ticket: first,
            reason: RunFailure::AnalysisFailed,
        }),
        Update::Stale
    );

    let mut wrong = doc.clone();
    wrong.post_instance_id = "12345678-1234-4000-8000-000000000003".into();
    assert_eq!(
        adapter.deliver(WorkerEvent::Complete {
            ticket: second,
            document: Box::new(wrong)
        }),
        Update::Rejected(RejectResult::ContextMismatch)
    );
    assert_eq!(adapter.state(), RunState::Pending(second));
    assert!(adapter.current_result().is_none());
    assert_eq!(adapter.cancel(second), Update::Applied);
    assert_eq!(adapter.deliver(complete(second)), Update::Stale);
    assert_eq!(adapter.state(), RunState::Cancelled(second));

    let third = adapter.begin(context.clone()).unwrap();
    assert_eq!(
        adapter.deliver(WorkerEvent::Failed {
            ticket: third,
            reason: RunFailure::SourceUnavailable,
        }),
        Update::Applied
    );
    assert_eq!(
        adapter.state(),
        RunState::Failed(third, RunFailure::SourceUnavailable)
    );
    assert!(adapter.current_result().is_none());
    assert_eq!(adapter.deliver(complete(third)), Update::Stale);

    let fourth = adapter.begin(context).unwrap();
    assert_eq!(adapter.deliver(complete(fourth)), Update::Applied);
    let accepted = adapter.current_result().unwrap();
    let mut json = Vec::new();
    accepted.write_local_json(&mut json).unwrap();
    assert_eq!(read_local_json(json.as_slice()).unwrap(), doc);
    assert_eq!(adapter.cancel(fourth), Update::Stale);
}

#[test]
fn an_acknowledged_stop_preserves_only_that_runs_partial_points() {
    use crate::measure_presentation::MeasureState;
    let (context, doc) = fixture();
    let mut partial = doc.clone();
    let gap = &mut partial.results[0].curve[1];
    gap.state = MeasureState::NotMeasured;
    gap.value = None;
    gap.spread = None;
    let mut adapter = MeasureResultAdapter::new().unwrap();
    let old = adapter.begin(context.clone()).unwrap();
    let active = adapter.begin(context.clone()).unwrap();
    let stopped = |ticket, document: &MeasureDocument| WorkerEvent::Stopped {
        ticket,
        document: Some(Box::new(document.clone())),
    };
    assert_eq!(adapter.deliver(stopped(active, &partial)), Update::Stale);
    assert_eq!(adapter.request_stop(old), Update::Stale);
    assert_eq!(adapter.request_stop(active), Update::Applied);
    assert_eq!(adapter.state(), RunState::Stopping(active));
    assert!(adapter.current_result().is_none());
    assert!(adapter.prepare_export().is_none());
    assert_eq!(adapter.deliver(stopped(old, &partial)), Update::Stale);
    assert_eq!(
        adapter.deliver(WorkerEvent::Complete {
            ticket: active,
            document: Box::new(doc.clone()),
        }),
        Update::Stale
    );
    assert_eq!(
        adapter.deliver(stopped(active, &doc)),
        Update::Rejected(RejectResult::InvalidDocument)
    );
    assert_eq!(adapter.deliver(stopped(active, &partial)), Update::Applied);
    assert_eq!(adapter.state(), RunState::Partial(active));
    let result = adapter.current_result().unwrap();
    assert_eq!(result.document(), &partial);
    let curve = result.curve_by_id("response").unwrap().unwrap();
    assert_eq!(
        (curve.coverage().evaluated, curve.coverage().planned),
        (1, 2)
    );
    assert!(adapter.current_comparison().is_none());
    let intent = adapter.prepare_export().unwrap();
    adapter
        .write_selected_export(intent, |bytes| {
            assert_eq!(read_local_json(bytes).unwrap(), partial);
            Ok(())
        })
        .unwrap();
    assert_eq!(adapter.deliver(stopped(active, &partial)), Update::Stale);

    let next = adapter.begin(context).unwrap();
    assert_eq!(adapter.request_stop(next), Update::Applied);
    assert_eq!(
        adapter.deliver(WorkerEvent::Stopped {
            ticket: next,
            document: None
        }),
        Update::Applied
    );
    assert_eq!(adapter.state(), RunState::Cancelled(next));
    assert!(adapter.current_result().is_none());
    assert!(adapter.prepare_export().is_none());
}

#[test]
fn oversized_result_is_displayable_but_never_opens_a_save_chooser() {
    use crate::measure_export::MAX_LOCAL_JSON_BYTES;
    let (context, mut doc) = fixture();
    doc.condition_name = "x".repeat(MAX_LOCAL_JSON_BYTES + 1);
    let mut adapter = MeasureResultAdapter::new().unwrap();
    assert!(matches!(
        adapter.prepare_export_checked(),
        Err(PrepareExportError::NoCurrentResult)
    ));
    let ticket = adapter.begin(context).unwrap();
    assert_eq!(
        adapter.deliver(WorkerEvent::Complete {
            ticket,
            document: Box::new(doc)
        }),
        Update::Applied
    );
    assert!(adapter
        .current_result()
        .unwrap()
        .curve_by_id("response")
        .unwrap()
        .is_some());
    assert!(matches!(
        adapter.prepare_export_checked(),
        Err(PrepareExportError::Encode(ExportError::TooLarge))
    ));
    assert!(adapter.pending_export_intent().is_none());
    assert_eq!(adapter.state(), RunState::Ready(ticket));
}

#[test]
fn export_rechecks_the_selected_ticket_before_opening_any_destination() {
    let (context, first_doc) = fixture();
    let mut next_doc = first_doc.clone();
    next_doc.measured_at_unix_ms += 1;
    let mut adapter = MeasureResultAdapter::new().unwrap();
    let first = adapter.begin(context.clone()).unwrap();
    assert!(adapter.prepare_export().is_none());
    adapter.deliver(WorkerEvent::Complete {
        ticket: first,
        document: Box::new(first_doc),
    });
    let old_dialog = adapter.prepare_export().unwrap();
    let second = adapter.begin(context).unwrap();
    assert!(matches!(
        adapter.write_selected_export(old_dialog, |_| panic!("stale export wrote")),
        Err(SelectedExportError::StaleIntent)
    ));
    adapter.deliver(WorkerEvent::Complete {
        ticket: second,
        document: Box::new(next_doc.clone()),
    });

    let replaced = adapter.prepare_export().unwrap();
    let cancelled = adapter.prepare_export().unwrap();
    assert!(matches!(
        adapter.write_selected_export(replaced, |_| panic!("replaced export wrote")),
        Err(SelectedExportError::StaleIntent)
    ));
    assert!(adapter.cancel_export(cancelled));
    assert!(matches!(
        adapter.write_selected_export(cancelled, |_| panic!("cancelled export wrote")),
        Err(SelectedExportError::StaleIntent)
    ));

    let failed = adapter.prepare_export().unwrap();
    assert!(matches!(
        adapter.write_selected_export(failed, |_| Err(io::Error::new(
            io::ErrorKind::PermissionDenied,
            "fixture"
        ))),
        Err(SelectedExportError::LocalWrite(_))
    ));
    assert!(matches!(
        adapter.write_selected_export(failed, |_| panic!("replayed export wrote")),
        Err(SelectedExportError::StaleIntent)
    ));
    let selected = adapter.prepare_export().unwrap();
    adapter
        .write_selected_export(selected, |bytes| {
            assert_eq!(read_local_json(bytes).unwrap(), next_doc);
            Ok(())
        })
        .unwrap();
    assert!(matches!(
        adapter.write_selected_export(selected, |_| panic!("duplicate export wrote")),
        Err(SelectedExportError::StaleIntent)
    ));
}

#[test]
fn progress_uses_only_current_counts_and_freezes_while_stopping() {
    let (context, _) = fixture();
    let mut adapter = MeasureResultAdapter::new().unwrap();
    let old = adapter.begin(context.clone()).unwrap();
    let progress = |evaluated, planned| RunProgress { evaluated, planned };
    assert!(adapter.report_progress(old, progress(3, 5)));
    let fresh = adapter.begin(context).unwrap();
    assert!(adapter.current_progress().is_none());
    assert!(!adapter.report_progress(old, progress(4, 5)));
    assert!(!adapter.report_progress(fresh, progress(0, 0)));
    assert!(!adapter.report_progress(fresh, progress(6, 5)));
    assert!(adapter.report_progress(fresh, progress(2, 5)));
    assert!(adapter.report_progress(fresh, progress(2, 8)));
    assert!(!adapter.report_progress(fresh, progress(1, 8)));
    assert!(!adapter.report_progress(fresh, progress(3, 7)));
    assert_eq!(adapter.current_progress(), Some(progress(2, 8)));
    assert_eq!(adapter.request_stop(fresh), Update::Applied);
    assert!(!adapter.report_progress(fresh, progress(5, 8)));
    assert_eq!(adapter.current_progress(), Some(progress(2, 8)));
    assert_eq!(
        adapter.deliver(WorkerEvent::Stopped {
            ticket: fresh,
            document: None
        }),
        Update::Applied
    );
    assert!(adapter.current_progress().is_none());
}

#[test]
fn empty_worker_reply_never_enables_save_but_explicit_missing_result_is_visible() {
    use crate::measure_presentation::{Mark, MeasureState};
    let (context, mut doc) = fixture();
    let mut adapter = MeasureResultAdapter::new().unwrap();
    let ticket = adapter.begin(context).unwrap();
    let mut empty = doc.clone();
    empty.results.clear();
    let complete = |document| WorkerEvent::Complete {
        ticket,
        document: Box::new(document),
    };
    assert_eq!(
        adapter.deliver(complete(empty)),
        Update::Rejected(RejectResult::InvalidDocument)
    );
    assert_eq!(adapter.state(), RunState::Pending(ticket));
    assert!(adapter.current_result().is_none());
    assert!(adapter.prepare_export().is_none());

    let metric = &mut doc.results[0];
    metric.value = None;
    metric.spread = None;
    metric.state = MeasureState::BelowFloor;
    metric.curve.clear();
    assert_eq!(adapter.deliver(complete(doc)), Update::Applied);
    let result = adapter.current_result().unwrap();
    let curve = result.curve_by_id("response").unwrap().unwrap();
    assert_eq!(curve.summary().mark(), Mark::Missing);
    assert_eq!(curve.summary().tag(), Some("BELOW FLOOR"));
    assert!(adapter.prepare_export().is_some());
}
