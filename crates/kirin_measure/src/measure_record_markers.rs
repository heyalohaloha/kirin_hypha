//! 測れなかった区間と take の終わりを、Record の列へ欠けの印の行として置く。
use super::*;

pub(super) fn push_record_timeline_markers_until(
    trace: &mut RecordTraceDrain<'_>,
    sample_rate: u32,
    native_frames_total: u64,
) -> usize {
    let native_delta = native_frames_total.saturating_sub(trace.timeline.origin_native_frames);
    let t_native_frames = trace
        .timeline
        .offset_native_frames
        .saturating_add(native_delta);
    let end_t_ms = native_frames_to_ms(t_native_frames, sample_rate);
    let mut pushed = push_record_trace_floor_until(
        trace.queue,
        trace.timeline.generation,
        &mut trace.cursor,
        sample_rate,
        end_t_ms,
        true,
    );
    let grid_native_frames = t_ms_to_native_frames(end_t_ms, sample_rate);
    if t_native_frames != grid_native_frames {
        let t_frames_48k = trace
            .timeline
            .offset_frames_48k
            .saturating_add(native_frames_to_48k(native_delta, sample_rate));
        push_record_trace_sample(
            trace.queue,
            RecordTraceSample::missing_marker(
                trace.timeline.generation,
                end_t_ms,
                t_frames_48k,
                Some(t_native_frames),
            ),
        );
        pushed += 1;
    }
    pushed
}

pub(super) fn push_record_trace_to_record_take_clock(
    queue: &RecordTraceQueue,
    generation: u64,
    tracker: &RecordTakeTracker,
    cursor: &mut RecordTraceCursor<'_>,
    sample_rate: u32,
) -> usize {
    let Some(snapshot) = tracker.snapshot(generation) else {
        return 0;
    };
    push_record_trace_clock_markers_until(
        queue,
        generation,
        cursor,
        sample_rate,
        snapshot.duration_samples,
    )
}

pub(super) fn push_record_trace_clock_markers_until(
    queue: &RecordTraceQueue,
    generation: u64,
    cursor: &mut RecordTraceCursor<'_>,
    sample_rate: u32,
    end_native_frames: u64,
) -> usize {
    let end_t_ms = native_frames_to_ms(end_native_frames, sample_rate);
    let mut pushed =
        push_record_trace_floor_until(queue, generation, cursor, sample_rate, end_t_ms, true);
    let grid_native_frames = t_ms_to_native_frames(end_t_ms, sample_rate);
    if end_native_frames != grid_native_frames {
        push_record_trace_sample(
            queue,
            RecordTraceSample::missing_marker(
                generation,
                end_t_ms,
                native_frames_to_48k(end_native_frames, sample_rate),
                Some(end_native_frames),
            ),
        );
        pushed += 1;
    }
    pushed
}
