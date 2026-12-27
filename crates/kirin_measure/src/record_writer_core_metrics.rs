//! Record の 1 点が主要な値を持つか（数でない値は持たない扱い）と、候補の良さ。
use super::*;

pub(super) fn measure_has_core_metrics(m: &MeasureResult) -> bool {
    m.lufs_m.is_some_and(f64::is_finite)
        && m.true_peak.is_some_and(f64::is_finite)
        && m.crest.is_some_and(f64::is_finite)
}

pub(super) fn with_trace_silence_core(mut result: MeasureResult) -> MeasureResult {
    result.lufs_m = Some(TRACE_SILENCE_LUFS);
    result.true_peak = Some(TRACE_SILENCE_TRUE_PEAK_DBTP);
    result.crest = Some(TRACE_SILENCE_CREST_DB);
    result
}

pub(super) fn measured_trace_result_for_bake(sample: &RecordTraceSample) -> Option<MeasureResult> {
    if sample.kind != RecordTraceKind::Measured {
        return None;
    }
    if measure_has_core_metrics(&sample.result) {
        return Some(sample.result.clone());
    }
    None
}

pub(super) fn measure_quality_score(m: &MeasureResult) -> u8 {
    let core_fields = m.lufs_m.is_some_and(f64::is_finite) as u8
        + m.true_peak.is_some_and(f64::is_finite) as u8
        + m.crest.is_some_and(f64::is_finite) as u8;
    let phase_fields = m.n_prime.is_some_and(|a| a.iter().all(|v| v.is_finite())) as u8
        + m.sharpness.is_some_and(f64::is_finite) as u8;
    let signal_bonus = if is_trace_silence_floor(m) { 0 } else { 8 };
    signal_bonus + core_fields + phase_fields
}

pub(super) fn is_trace_silence_floor(m: &MeasureResult) -> bool {
    m.lufs_m.is_some_and(|v| v <= TRACE_SILENCE_LUFS + 0.1)
        && m.true_peak
            .is_some_and(|v| v <= TRACE_SILENCE_TRUE_PEAK_DBTP + 0.1)
        && m.crest.is_some_and(|v| v.abs() <= 0.1)
}
