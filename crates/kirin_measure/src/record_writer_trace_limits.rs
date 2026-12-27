//! Non-RT legacy Record retention guard. Never changes DAW playback or transport ownership.
use super::*;

pub(super) const MAX_TRACE_DURATION_MS: u64 = 12 * 60 * 60 * 1_000;
/// Nominal 12h at 100ms plus capacity for boundary markers. At 8h the nominal grid
/// uses 288,000 entries. This is a count cap, not an RSS or total disk budget.
pub(super) const MAX_TRACE_ROWS: usize = 450_000;
pub(super) const TRACE_RETENTION_LIMIT: &str = "record_trace_retention_limit";

pub(super) fn within_trace_limits(existing_rows: usize, observed_duration_ms: u64) -> bool {
    existing_rows < MAX_TRACE_ROWS && observed_duration_ms <= MAX_TRACE_DURATION_MS
}
pub(super) fn mark_trace_limit(ctx: &mut RecordingCtx) {
    ctx.writer.set_validity(false);
    ctx.writer.mark_integrity_degraded();
    ctx.writer.add_integrity_reason(TRACE_RETENTION_LIMIT);
}

pub(super) fn drain_trace_queue_into_writer(
    ctx: &mut RecordingCtx,
    queue: &RecordTraceQueue,
) -> TraceDrainStats {
    let mut stats = TraceDrainStats::default();
    for sample in drain_record_trace_queue_for_generation(queue, ctx.record_generation) {
        stats.samples += 1;
        let t_ms = sample.t_ms;
        mark_trace_time(ctx, t_ms, sample.t_frames_48k, sample.t_native_frames);
        if !within_trace_limits(ctx.trace_samples.len(), t_ms) {
            mark_trace_limit(ctx);
            continue; // Drain the queue and keep measuring; do not publish a falsely complete Record.
        }
        if sample.has_measured_core()
            && t_ms >= ctx.next_frame_ms
            && writer_append_trace_frame(ctx, t_ms, &sample.result)
        {
            ctx.next_frame_ms = (t_ms / FRAME_INTERVAL_MS + 1) * FRAME_INTERVAL_MS;
            stats.frames += 1;
        }
        if sample.include_psb
            && sample.kind == RecordTraceKind::Measured
            && t_ms >= ctx.next_psb_ms
            && writer_append_psb(ctx, t_ms, &sample.result)
        {
            ctx.next_psb_ms = (t_ms / PSB_INTERVAL_MS + 1) * PSB_INTERVAL_MS;
        }
        ctx.trace_samples.push(sample);
    }
    ctx.trace_sample_count = ctx.trace_sample_count.saturating_add(stats.samples);
    stats
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn legacy_record_retention_limit_does_not_cut_off_nominal_eight_hours() {
        let eight_hours_ms = 8 * 60 * 60 * 1_000;
        assert!(within_trace_limits(
            (eight_hours_ms / FRAME_INTERVAL_MS) as usize,
            eight_hours_ms
        ));
        assert!(within_trace_limits(
            MAX_TRACE_ROWS - 1,
            MAX_TRACE_DURATION_MS
        ));
        assert!(!within_trace_limits(MAX_TRACE_ROWS, MAX_TRACE_DURATION_MS));
        assert!(!within_trace_limits(0, MAX_TRACE_DURATION_MS + 1));
        assert!(!within_trace_limits(0, u64::MAX));
    }
}
