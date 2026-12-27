//! A closed Record never stays FINALIZING. The writer closes one Record generation; when the
//! Measure Thread's drain did not close that generation's display (a worker that finalized
//! another generation, or none that sealed), the close settles it: a sealed drain shows the
//! result, an unsealed one shows that the final measurement is unavailable. A newer Record's display
//! is never touched by an older close.
use super::super::tests::{full_measure_result, isolated_base, make_ctx_with_sample_rate};
use super::*;
use crate::plugin_data::Role;
use crate::record_mark::new_record_mark_queue;
use crate::License;
use crate::{RecordDisplaySnapshot, RecordDisplayStatus};
use std::sync::atomic::AtomicU64;

/// A Record the Measure Thread entered: its display is live with measured values.
fn entered_record(sm: &RecordStateMachine) -> u64 {
    sm.try_enter_record(License::Os).unwrap();
    let generation = sm.generation();
    sm.mark_record_display_measure_started(generation);
    generation
}

fn summary() -> SessionSummary {
    SessionSummary {
        lufs_i: Some(-18.4),
        max_true_peak: Some(-15.9),
        ..SessionSummary::default()
    }
}

/// The IO Thread closes the writer of `generation` after its Stop.
fn close(sm: &Arc<RecordStateMachine>, generation: u64, seal_at_start: u64) -> std::path::PathBuf {
    let base = isolated_base();
    let mut ctx = make_ctx_with_sample_rate(&base, Role::Post, now_epoch_ms(), 48_000);
    ctx.writer
        .set_record_session_id(Some(format!("record-close-display-{generation}")));
    ctx.record_generation = generation;
    ctx.seal_at_start = seal_at_start;
    let diagnostic_path = ctx
        .failed_path
        .with_file_name(format!("record-close-display-{generation}.json"));
    let measure = Arc::new(Mutex::new(full_measure_result()));
    let session_summary = Arc::new(Mutex::new(Some(summary())));
    let no_drop = Arc::new(AtomicU64::new(0));
    close_recording_context(
        sm,
        &measure,
        Some(&session_summary),
        &no_drop,
        &no_drop,
        Some(&new_record_trace_queue()),
        None,
        Some(&new_record_mark_queue()),
        ctx,
    )
    .unwrap();
    diagnostic_path
}

fn display(sm: &RecordStateMachine) -> RecordDisplaySnapshot {
    sm.try_record_display_snapshot().expect("display snapshot")
}

#[test]
fn a_sealed_drain_that_finalized_another_generation_still_shows_the_record_result() {
    let sm = Arc::new(RecordStateMachine::new());
    let generation = entered_record(&sm);
    let seal_at_start = sm.seal();
    sm.exit_record();
    // The drain completes and seals, but its worker finalizes a generation it remembered from
    // elsewhere: this Record's own display is left FINALIZING by the Measure Thread.
    sm.finalize_record_display(generation + 1, Some(summary()));
    sm.bump_seal();
    close(&sm, generation, seal_at_start);

    let shown = display(&sm);
    assert_eq!(
        (shown.generation, shown.status),
        (generation, RecordDisplayStatus::Finalized),
        "a closed Record shows its result, never RECORD FINALIZING"
    );
    assert_eq!(shown.summary.and_then(|s| s.lufs_i), Some(-18.4));
    assert_eq!(shown.artifact, RecordArtifact::Diagnostic);
}

#[test]
fn a_close_without_a_seal_shows_the_final_measurement_unavailable() {
    let sm = Arc::new(RecordStateMachine::new());
    let generation = entered_record(&sm);
    let seal_at_start = sm.seal();
    sm.exit_record();
    // No worker drains this Record: the writer stops waiting once the drain makes no progress.
    let path = close(&sm, generation, seal_at_start);
    let bytes = std::fs::read(path).expect("failed diagnostic retained");
    let disk: serde_json::Value = serde_json::from_slice(&bytes).expect("diagnostic JSON");
    assert_eq!(disk["status"], "closed");
    assert!(
        disk.get("lufs_i").is_none(),
        "unsealed stale aggregate is not the final I"
    );
    assert!(
        disk.get("plr").is_none(),
        "do not derive a final PLR from stale I"
    );
    assert!(disk["integrity_reasons"]
        .as_array()
        .unwrap()
        .iter()
        .any(|v| v == "drain_seal_timeout"));

    let shown = display(&sm);
    assert_eq!(
        (shown.generation, shown.status),
        (generation, RecordDisplayStatus::Unavailable),
        "an unsealed close is never presented as a final result, nor left FINALIZING"
    );
    assert!(shown.summary.is_none());
}

#[test]
fn an_older_close_never_touches_a_newer_record() {
    let sm = Arc::new(RecordStateMachine::new());
    let older = entered_record(&sm);
    let seal_at_start = sm.seal();
    sm.exit_record();
    sm.bump_seal();
    let newer = entered_record(&sm);
    close(&sm, older, seal_at_start);

    let shown = display(&sm);
    assert_eq!(
        (shown.generation, shown.status),
        (newer, RecordDisplayStatus::Live)
    );
    assert!(shown.summary.is_none());
}

#[test]
fn a_close_after_the_drain_finalized_its_record_keeps_that_result() {
    let sm = Arc::new(RecordStateMachine::new());
    let generation = entered_record(&sm);
    let seal_at_start = sm.seal();
    sm.exit_record();
    let drained = SessionSummary {
        lufs_i: Some(-20.0),
        ..SessionSummary::default()
    };
    sm.finalize_record_display(generation, Some(drained));
    sm.bump_seal();
    close(&sm, generation, seal_at_start);

    let shown = display(&sm);
    assert_eq!(shown.status, RecordDisplayStatus::Finalized);
    assert_eq!(
        shown.summary.and_then(|s| s.lufs_i),
        Some(-20.0),
        "the drain's own result stays"
    );
}

#[test]
fn a_sealed_stop_with_a_failed_artifact_write_preserves_recovery_staging() {
    // Two local test fixtures: both IO paths (with or without a MARK queue) must surface the
    // failed write. Making the temp filename a directory does not fill a real volume.
    for with_marks in [false, true] {
        let sm = Arc::new(RecordStateMachine::new());
        let generation = entered_record(&sm);
        let seal_at_start = sm.seal();
        sm.exit_record();
        sm.bump_seal();
        let base = isolated_base();
        let mut ctx = make_ctx_with_sample_rate(&base, Role::Post, now_epoch_ms(), 48_000);
        // No frames/session: the expected write is the diagnostic side, never a public pair.
        ctx.record_generation = generation;
        ctx.seal_at_start = seal_at_start;
        let staging = ctx.staging_path.clone();
        let final_path = ctx.final_path.clone();
        let failed = ctx.failed_path.clone();
        let mut blocked = failed.as_os_str().to_os_string();
        blocked.push(".tmp");
        std::fs::create_dir_all(std::path::PathBuf::from(blocked)).unwrap();
        let measure = Arc::new(Mutex::new(full_measure_result()));
        let summary = Arc::new(Mutex::new(Some(summary())));
        let no_drop = Arc::new(AtomicU64::new(0));
        let marks = new_record_mark_queue();
        let err = close_recording_context(
            &sm,
            &measure,
            Some(&summary),
            &no_drop,
            &no_drop,
            Some(&new_record_trace_queue()),
            None,
            with_marks.then_some(&marks),
            ctx,
        )
        .unwrap_err();
        assert_eq!(
            err,
            "Record could not be written; check free space and folder access"
        );
        assert_eq!(display(&sm).artifact, RecordArtifact::WriteFailed);
        assert!(staging.is_file());
        assert!(!final_path.exists());
        assert!(!failed.exists());
        assert_eq!(display(&sm).status, RecordDisplayStatus::Unavailable);
    }
}

#[test]
fn legacy_snapshot_failure_settles_only_its_record_and_preserves_staging() {
    for newer_active in [false, true] {
        let sm = Arc::new(RecordStateMachine::new());
        let generation = entered_record(&sm);
        let seal_at_start = sm.seal();
        sm.exit_record();
        sm.bump_seal();
        let newer = newer_active.then(|| entered_record(&sm));
        let base = isolated_base();
        let mut ctx = make_ctx_with_sample_rate(&base, Role::Post, now_epoch_ms(), 48_000);
        ctx.record_generation = generation;
        ctx.seal_at_start = seal_at_start;
        let staging = ctx.staging_path.clone();
        let final_path = ctx.final_path.clone();
        let failed = ctx.failed_path.clone();
        let original = std::fs::read(&staging).unwrap();
        let measure = Arc::new(Mutex::new(full_measure_result()));
        let result = std::panic::catch_unwind(|| {
            let _held = measure.lock().unwrap();
            panic!("simulated legacy snapshot failure");
        });
        assert!(result.is_err() && measure.is_poisoned());
        let no_drop = Arc::new(AtomicU64::new(0));
        let err = close_recording_context(
            &sm, &measure, None, &no_drop, &no_drop, None, None, None, ctx,
        )
        .unwrap_err();
        assert!(err.starts_with("Record final measurement could not be read:"));
        assert_eq!(std::fs::read(&staging).unwrap(), original);
        assert!(!final_path.exists() && !failed.exists());
        let shown = display(&sm);
        assert_eq!(
            (shown.generation, shown.status),
            newer.map_or((generation, RecordDisplayStatus::Unavailable), |owner| (
                owner,
                RecordDisplayStatus::Live
            ))
        );
    }
}

#[test]
fn close_keeps_the_generation_snapshot_after_a_new_record_replaces_the_queue() {
    use super::super::tests::read_output_for_final;
    use crate::plugin_data::{Annotation, AnnotationMark};
    let base = isolated_base();
    let mut ctx = make_ctx_with_sample_rate(&base, Role::Post, now_epoch_ms(), 48_000);
    ctx.record_generation = 7;
    let output = ctx.final_path.clone();
    let queue = new_record_mark_queue();
    let mark = |generation, memo: &str| PendingRecordMark {
        generation,
        annotation: Annotation {
            t: "2026-07-14T00:00:00Z".into(),
            memo: memo.into(),
            mark: Some(AnnotationMark {
                schema_version: "record_mark.v1".into(),
                id: "same-fixture-label".into(),
                basis: crate::record_mark::RECORD_MARK_BASIS.into(),
                producer_position_samples: 481,
                clock_source: "audio_render_timeline".into(),
                wav_position_samples: None,
            }),
        },
    };
    queue.lock().unwrap().push_back(mark(7, "Fix"));
    // Capture the phase before the wait; then deterministically make a new generation replace it.
    let batch = snapshot_close_marks(&ctx, Some(&queue));
    {
        let mut pending = queue.lock().unwrap();
        pending.clear();
        pending.push_back(mark(8, "Hold"));
    }
    let outcome = writer_close_with_receipt(ctx, None, batch);
    assert_ne!(outcome, RecordArtifact::WriteFailed);
    let closed = read_output_for_final(&output);
    assert_eq!(closed.annotations.len(), 1);
    assert_eq!(closed.annotations[0].memo, "Fix");
    assert_eq!(
        queue.lock().unwrap().front().unwrap().annotation.memo,
        "Hold"
    );
}
