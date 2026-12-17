//! Named A/B editor facts only; never accepts commands or sample content.
use super::*;
use kirin_measure::watch_link::ChainAbInput;
#[repr(C)]
pub struct KirinWatchChainAbV1 {
    opaque_pre2: u64,
    format_epoch: u64,
    rate: u32,
    channels: u8,
    availability: u8,
    placement: u8,
    phase: u8,
    reason: u8,
    side: u8,
    audio_qualified: u8,
    format_state: u8,
    return_state: u8,
    tail_proof: u8,
    reserved: [u8; 2],
}
/// # Safety
/// The live handle and optional ABI packet must be valid and readable for this call.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_chain_ab(
    handle: *mut KirinHyphaEngine,
    packet: *const KirinWatchChainAbV1,
    size: usize,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return;
        };
        let view = if size == std::mem::size_of::<KirinWatchChainAbV1>() {
            unsafe { packet.as_ref() }
        } else {
            None
        };
        let p = view
            .filter(|p| {
                p.reserved == [0; 2]
                    && p.availability <= 3
                    && p.placement <= 2
                    && p.phase <= 4
                    && p.reason <= 10
                    && p.side <= 3
                    && p.audio_qualified <= 1
                    && p.format_state <= 3
                    && p.return_state <= 4
                    && p.tail_proof <= 2
            })
            .map(|p| ChainAbInput {
                opaque_pre2: p.opaque_pre2,
                format_epoch: p.format_epoch,
                rate: p.rate,
                channels: p.channels,
                availability: p.availability,
                placement: p.placement,
                phase: p.phase,
                reason: p.reason,
                side: p.side,
                audio_qualified: p.audio_qualified == 1,
                format_state: p.format_state,
                return_state: p.return_state,
                tail_proof: p.tail_proof,
            });
        engine.watch_share.observe_chain_ab(p);
    }));
}
