//! Additive and independently bounded facts, downstream of the normal Watch envelope.
use super::*;
use std::time::Instant;
pub(super) fn append(wire: &mut String, row: &Metadata, frame: &Frame<'_>, now: Instant) {
    if frame.blind || frame.opened.is_none() {
        return;
    }
    let Some((view, _)) = frame.view else { return };
    if view.is_frequency_delta() {
        spectrum_compare::append(wire, row, now, MAX_WATCH_BYTES);
        spectrum_marks::append(wire, row, now, MAX_WATCH_BYTES);
        spectrum_psb::append(wire, row, now, MAX_WATCH_BYTES);
    }
    if view.is_frequency_spectrum() {
        spectrum_low_peaks::append(wire, row, now, MAX_WATCH_BYTES);
    }
    if view.has_meter_detail() {
        chain_ab::append(wire, row, now, MAX_WATCH_BYTES);
    }
    if view.is_time_or_level_pair() {
        time_pair_proof::append(wire, row, now, MAX_WATCH_BYTES);
    }
    if view.is_run_summary() {
        meter_run_summary::append(wire, row, now, MAX_WATCH_BYTES);
    }
    time_sharp::append(wire, row, now, MAX_WATCH_BYTES, view);
    if view.is_reference() && frame.measurement == Some(Measurement::TwoMix) {
        reference_state::append(wire, row, now, MAX_WATCH_BYTES);
        reference_match::append(wire, row, now, MAX_WATCH_BYTES);
        reference_version_state::append(wire, row, now, MAX_WATCH_BYTES);
    }
    if view.is_sharp_needle() {
        meter_pre_needle::append(wire, row, now, MAX_WATCH_BYTES);
        if frame.measurement == Some(Measurement::TwoMix) {
            reference_lu_detail::append(wire, row, now, MAX_WATCH_BYTES);
        }
    }
}
