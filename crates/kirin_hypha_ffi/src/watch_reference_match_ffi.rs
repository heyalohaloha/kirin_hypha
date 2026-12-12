//! Existing native Reference roles and lower-A state only.
use super::*;
use kirin_measure::watch_link::ReferenceMatchInput;
use std::time::{Duration, Instant};

#[repr(C)]
pub struct KirinWatchReferenceMatchV1 {
    revision: u64,
    handoff_attempt: u64,
    gain: f64,
    peak_shortfall: f64,
    range_shortfall: f64,
    attenuation: f64,
    role: u8,
    match_state: u8,
    lower_state: u8,
    handoff_source: u8,
    handoff_phase: u8,
    reserved: [u8; 3],
}
/// # Safety
/// Non-null handle and packet point to the live engine and matching readable ABI.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_reference_match(
    handle: *mut KirinHyphaEngine,
    packet: *const KirinWatchReferenceMatchV1,
    size: usize,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return;
        };
        engine
            .watch_share
            .observe_reference_match(unsafe { decode_reference_match(packet, size) });
    }));
}

// Private JUCE bridge; the installed plugin does not export this symbol.
// Sample Rust time before asking the same controller clock for remaining
// life, so thread delays on either side cannot renew the producer's lease.
// Called by the non-RT control thread; the clock callback reads no engine state.
#[no_mangle]
unsafe extern "C" fn kirin_hypha_private_watch_reference_match_deadline(
    handle: *mut KirinHyphaEngine,
    packet: *const KirinWatchReferenceMatchV1,
    size: usize,
    failed_at_ms: f64,
    source_now_ms: Option<unsafe extern "C" fn() -> f64>,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return;
        };
        let input = unsafe { decode_reference_match(packet, size) };
        let deadline = input
            .as_ref()
            .filter(|input| input.handoff_phase == 3)
            .and_then(|_| {
                let started = Instant::now();
                let clock = source_now_ms?;
                let age_ms = unsafe { clock() } - failed_at_ms;
                if !failed_at_ms.is_finite()
                    || failed_at_ms < 0.0
                    || !(0.0..1500.0).contains(&age_ms)
                {
                    return None;
                }
                let remaining_ms = (1500.0 - age_ms).floor() as u64;
                started.checked_add(Duration::from_millis(remaining_ms))
            });
        engine
            .watch_share
            .observe_reference_match_with_producer_deadline(input, deadline);
    }));
}

unsafe fn decode_reference_match(
    packet: *const KirinWatchReferenceMatchV1,
    size: usize,
) -> Option<ReferenceMatchInput> {
    (size == size_of::<KirinWatchReferenceMatchV1>() && aligned(packet))
        .then(|| unsafe { packet.as_ref() })
        .flatten()
        .filter(|p| {
            p.reserved == [0; 3]
                && p.match_state <= 6
                && p.lower_state <= 2
                && p.handoff_source <= 2
                && p.handoff_phase <= 3
        })
        .map(|p| ReferenceMatchInput {
            revision: p.revision,
            role: p.role,
            match_state: p.match_state,
            lower_state: p.lower_state,
            handoff_source: p.handoff_source,
            handoff_phase: p.handoff_phase,
            handoff_attempt: p.handoff_attempt,
            gain: p.gain,
            peak_shortfall: p.peak_shortfall,
            range_shortfall: p.range_shortfall,
            attenuation: p.attenuation,
        })
}
