//! Additive and independently bounded facts, downstream of the normal Watch envelope.
use super::*;
use std::time::Instant;

pub(super) struct Scope {
    pub(super) live_signal: bool,
    pub(super) live_meter: bool,
    pub(super) ordinary_pair: bool,
}

pub(super) fn append(
    wire: &mut String,
    row: &Metadata,
    frame: &Frame<'_>,
    now: Instant,
    selected_mix_revision: Option<u64>,
    scope: Scope,
) {
    let Scope {
        live_signal,
        live_meter,
        ordinary_pair,
    } = scope;
    if frame.blind || frame.opened.is_none() {
        return;
    }
    let Some((view, _)) = frame.view else {
        // B BALANCE is deliberately not a remotely addressable view. The
        // existing local-only Balance staging can still prove that the
        // selected 2MIX is displaying B for these additive facts.
        if frame.measurement == Some(Measurement::TwoMix)
            && row
                .reference_series
                .balance
                .as_ref()
                .is_some_and(|balance| {
                    balance.live(now)
                        && Some(balance.value.reference_revision) == selected_mix_revision
                })
        {
            reference_state::append(wire, row, now, MAX_WATCH_BYTES, true);
            reference_match::append(wire, row, now, MAX_WATCH_BYTES, true, live_signal);
        }
        return;
    };
    if live_signal && ordinary_pair && view.is_frequency_delta() {
        spectrum_compare::append(wire, row, now, MAX_WATCH_BYTES);
        spectrum_marks::append(wire, row, now, MAX_WATCH_BYTES);
        spectrum_psb::append(wire, row, now, MAX_WATCH_BYTES);
    }
    if live_signal && ordinary_pair && view.is_frequency_spectrum() {
        spectrum_low_peaks::append(wire, row, now, MAX_WATCH_BYTES);
    }
    if view.has_meter_detail() {
        chain_ab::append(wire, row, now, MAX_WATCH_BYTES, live_signal);
    }
    if live_signal && live_meter && ordinary_pair && view.is_time_or_level_pair() {
        time_pair_proof::append(wire, row, now, MAX_WATCH_BYTES);
    }
    // RUN comes from the live meter history, unlike independent spectrum clocks.
    if live_signal && live_meter && view.is_run_summary() {
        meter_run_summary::append(wire, row, now, MAX_WATCH_BYTES);
    }
    if live_signal && ordinary_pair {
        time_sharp::append(wire, row, now, MAX_WATCH_BYTES, view);
    }
    if view.is_reference() && frame.measurement == Some(Measurement::TwoMix) {
        reference_state::append(wire, row, now, MAX_WATCH_BYTES, false);
        reference_match::append(wire, row, now, MAX_WATCH_BYTES, false, live_signal);
        reference_version_state::append(wire, row, now, MAX_WATCH_BYTES, live_signal);
    }
    if view.is_sharp_needle() {
        meter_pre_needle::append(
            wire,
            row,
            now,
            MAX_WATCH_BYTES,
            live_signal && ordinary_pair,
        );
        if frame.measurement == Some(Measurement::TwoMix) {
            reference_lu_detail::append(
                wire,
                row,
                selected_mix_revision,
                now,
                MAX_WATCH_BYTES,
                live_signal && live_meter && ordinary_pair,
            );
        }
    }
}
