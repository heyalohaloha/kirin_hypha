//! The IO Thread closes one Record writer: it waits for the Measure Thread's post-drain seal,
//! then bakes the final summary, integrity and take into the record.
use super::*;
use crate::record_mark::PendingRecordMark;

/// Record 終了 (B-043 セッション集計注入版)。
///
/// `summary` が `Some` の場合、`set_session_aggregates()` で LUFS-I / LRA / PLR
/// を JSON に焼き込んでから close する。Measure Thread が Record 中に共有スロットに
/// 書いた最新値を呼出側が `take_session_summary` で読んで渡す。
pub fn writer_close_with_summary(ctx: RecordingCtx, summary: Option<SessionSummary>) -> bool {
    writer_close_with_receipt(ctx, summary, None) != RecordArtifact::WriteFailed
}

/// Record 終了時に受理済み MARK を同じ writer へ最終 drain してから close する。
///
/// 通常の Record→Watch と lifecycle shutdown がこの単一経路を共有することで、IO tick 間に
/// queue された最後の MARK も artifact に含める。queue の ACK は close 成功後だけ行う。
pub fn writer_close_with_summary_and_marks(
    ctx: RecordingCtx,
    summary: Option<SessionSummary>,
    record_mark_queue: &RecordMarkQueue,
) -> bool {
    let marks = snapshot_close_marks(&ctx, Some(record_mark_queue));
    writer_close_with_receipt(ctx, summary, marks) != RecordArtifact::WriteFailed
}

// A callback seal is the evidence for a final aggregate, not a populated shared slot.
pub(crate) fn final_record_summary<T>(sealed: bool, latest: Option<T>) -> Option<T> {
    if sealed {
        latest
    } else {
        None
    }
}

#[cfg(test)]
#[test]
fn final_record_summary_does_not_turn_a_partial_or_absent_summary_into_a_final_value() {
    for (sealed, latest, expected) in [
        (false, None, None),
        (false, Some(-23.5), None),
        (false, Some(0.0), None),
        (true, None, None),
        (true, Some(-23.5), Some(-23.5)),
        (true, Some(0.0), Some(0.0)),
    ] {
        assert_eq!(final_record_summary(sealed, latest), expected);
    }
}

type CloseMarks<'a> = (&'a RecordMarkQueue, Vec<PendingRecordMark>);

fn snapshot_close_marks<'a>(
    ctx: &RecordingCtx,
    queue: Option<&'a RecordMarkQueue>,
) -> Option<CloseMarks<'a>> {
    // Own the old generation's accepted annotations before waiting for a seal.
    // A newer Record may legitimately prune them from the shared bounded queue.
    queue.map(|q| {
        (
            q,
            pending_record_marks_for_generation(q, ctx.record_generation),
        )
    })
}

fn writer_close_with_receipt(
    mut ctx: RecordingCtx,
    summary: Option<SessionSummary>,
    marks: Option<CloseMarks<'_>>,
) -> RecordArtifact {
    let generation = ctx.record_generation;
    let mark_ack = marks.map(|(queue, batch)| {
        let ids = batch
            .iter()
            .filter_map(|p| p.annotation.mark.as_ref().map(|mark| mark.id.clone()))
            .collect::<Vec<_>>();
        persist_record_mark_batch(&mut ctx, batch);
        (queue, ids)
    });
    if let Some(s) = summary {
        ctx.writer.set_session_aggregates(s);
    }
    let artifact = writer_close_outcome(ctx);
    if artifact != RecordArtifact::WriteFailed {
        if let Some((queue, ids)) = mark_ack {
            acknowledge_record_marks(queue, generation, &ids);
        }
    }
    artifact
}

#[allow(clippy::too_many_arguments)]
pub(super) fn close_recording_context(
    record_sm: &Arc<RecordStateMachine>,
    measure_result: &Arc<Mutex<MeasureResult>>,
    session_summary: Option<&Arc<Mutex<Option<SessionSummary>>>>,
    overflow: &Arc<std::sync::atomic::AtomicU64>,
    oversized_drop: &Arc<std::sync::atomic::AtomicU64>,
    record_trace_queue: Option<&RecordTraceQueue>,
    record_take_tracker: Option<&RecordTakeTracker>,
    record_mark_queue: Option<&RecordMarkQueue>,
    mut ctx: RecordingCtx,
) -> Result<(), String> {
    let marks = snapshot_close_marks(&ctx, record_mark_queue);
    // ── B-132 (G-115-382) P1/共通B: drain-completion barrier ──────────────
    // Measure Thread が Record→Watch エッジで ring 残量を tight-drain → 最終 finalize →
    // session_summary 書込を完了し seal を前進させるのを **bounded** に待ってから取り出す。
    // これで「post-drain の確定スナップショット」のみ焼く（live meter は元々別スロット）。
    let sealed = wait_for_seal(
        record_sm,
        ctx.seal_at_start,
        record_trace_queue,
        SEAL_WAIT_NO_PROGRESS_TIMEOUT,
        SEAL_WAIT_ABSOLUTE_TIMEOUT,
    );
    // B-043: Record→Watch 遷移時に Measure Thread の最新セッション集計を取り出して注入。
    // The shared slot may contain a pre-drain aggregate. Consume it for this close,
    // but do not serialize it as final or turn missing values into a measured zero.
    let latest = session_summary.and_then(take_session_summary);
    let summary = final_record_summary(sealed, latest);
    let generation = ctx.record_generation;
    // B-076: この Record 中に ring 満杯で落ちたサンプル数 = 現在の累積 - 開始時 snapshot。
    let push_dropped = overflow
        .load(std::sync::atomic::Ordering::Relaxed)
        .saturating_sub(ctx.overflow_start);
    // B-125: oversized block で落ちたサンプル数（別カウンタの per-Record 差分）。
    let oversized_dropped = oversized_drop
        .load(std::sync::atomic::Ordering::Relaxed)
        .saturating_sub(ctx.oversized_drop_start);
    // 別計数のまま set_integrity に渡し、JSON へは合算を焼く（ZSA / B-125 裁定）。
    ctx.writer.set_integrity(push_dropped, oversized_dropped);
    // B-132 共通B: seal が timeout（measure 死 / shutdown / stall で finalize 不能）なら
    // 「不完全を不完全と記録」する（set_integrity の後に OR で立てる / silent truncation 排除）。
    if !sealed {
        log::warn!(
            "[writer] drain seal not observed (no progress for {:?}, or legacy absolute {:?} \
             exceeded) — marking integrity_degraded (incomplete tail)",
            SEAL_WAIT_NO_PROGRESS_TIMEOUT,
            SEAL_WAIT_ABSOLUTE_TIMEOUT
        );
        ctx.writer.mark_integrity_degraded();
        ctx.writer.add_integrity_reason("drain_seal_timeout");
    }
    if let Some(queue) = record_trace_queue {
        let _ = drain_trace_queue_into_writer(&mut ctx, queue);
    } else if let Err(error) = append_current_measure_snapshot(&mut ctx, measure_result) {
        // A poisoned legacy snapshot is not a completed close, even after the
        // queue has sealed. Keep the existing staging bytes for ordinary recovery.
        record_sm.mark_record_display_unavailable(generation);
        return Err(format!(
            "Record final measurement could not be read: {error}"
        ));
    }
    // BWF metadata must be attached before epoch selection. The subsequent close path may refresh
    // it again for persistence, but filtering cannot defer this read until after the tracker has
    // already been consumed.
    refresh_pair_record_metadata_if_missing(&mut ctx);
    apply_record_take_snapshot(&mut ctx, record_take_tracker);
    let artifact = writer_close_with_receipt(ctx, summary, marks);
    record_sm.record_artifact_at_close(generation, artifact);
    if artifact == RecordArtifact::WriteFailed {
        // An audio seal is not evidence that the record artifact was written. Leave already
        // finalized metering and newer generations alone, and leave staging to recovery.
        record_sm.mark_record_display_unavailable(generation);
        return Err("Record could not be written; check free space and folder access".into());
    }
    // The record of this generation is closed, so its display never stays FINALIZING past the
    // close. A drain that sealed without closing this generation's display (its worker finalized
    // another generation) shows the result; a close without the seal shows the final measurement
    // unavailable, as the record names its incomplete tail. A display the drain already closed,
    // or a newer Record's, is left as it is.
    if sealed {
        record_sm.finalize_record_display(generation, summary);
    } else {
        record_sm.mark_record_display_unavailable(generation);
    }
    Ok(())
}

/// Appends one owned MARK batch (normal tick or the close snapshot) and flushes once.
pub(super) fn persist_record_mark_batch(ctx: &mut RecordingCtx, pending: Vec<PendingRecordMark>) {
    if pending.is_empty() {
        return;
    }
    let mut appended = 0_usize;
    for pending_mark in pending {
        if ctx
            .writer
            .append_record_mark_if_absent(pending_mark.annotation)
        {
            appended = appended.saturating_add(1);
        }
    }
    if appended == 0 {
        return;
    }
    ctx.writer.heartbeat_now();
    match ctx.writer.flush() {
        Ok(()) => {}
        Err(error) => log::warn!(
            "[record_mark] flush failed; retaining {} queued MARK(s): {}",
            appended,
            error
        ),
    }
}

#[cfg(test)]
#[path = "record_writer_close_tests.rs"]
mod tests;
