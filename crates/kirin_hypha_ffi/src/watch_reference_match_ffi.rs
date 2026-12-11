//! Existing native Reference roles and lower-A state only.
use super::*;
use kirin_measure::watch_link::ReferenceMatchInput;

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
        let input = (size == size_of::<KirinWatchReferenceMatchV1>() && aligned(packet))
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
            });
        engine.watch_share.observe_reference_match(input);
    }));
}
