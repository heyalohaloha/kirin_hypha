//! Read-only Version selection and verified media status.
use super::*;
use kirin_measure::watch_link::ReferenceVersionStateInput;
#[repr(C)]
pub struct KirinWatchReferenceVersionStateV1 {
    revision: u64,
    selected_key: u64,
    audible_key: u64,
    candidate_key: u64,
    start: i64,
    end: i64,
    confidence: f64,
    rate: u32,
    candidate_rank: u32,
    media_remaining_ms: u32,
    selection: u8,
    alignment: u8,
    auto_state: u8,
    switching: u8,
    whole_selection: u8,
    media_state: u8,
    content_match: u8,
    reserved: u8,
}
/// # Safety
/// Non-null handle and ABI packet must be live, readable, and synchronized.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_reference_version_state(
    handle: *mut KirinHyphaEngine,
    packet: *const KirinWatchReferenceVersionStateV1,
    size: usize,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return;
        };
        let view = if size == size_of::<KirinWatchReferenceVersionStateV1>() && aligned(packet) {
            unsafe { packet.as_ref() }
        } else {
            None
        };
        let input = view
            .filter(|p| {
                p.reserved == 0
                    && p.selection <= 2
                    && p.alignment <= 3
                    && p.auto_state <= 3
                    && p.switching <= 4
                    && p.whole_selection <= 3
                    && p.media_state <= 4
                    && p.content_match <= 2
            })
            .map(|p| ReferenceVersionStateInput {
                revision: p.revision,
                selected_key: p.selected_key,
                audible_key: p.audible_key,
                candidate_key: p.candidate_key,
                candidate_rank: p.candidate_rank,
                confidence: p.confidence,
                start: p.start,
                end: p.end,
                rate: p.rate,
                media_remaining_ms: p.media_remaining_ms,
                selection: p.selection,
                alignment: p.alignment,
                auto_state: p.auto_state,
                switching: p.switching,
                whole_selection: p.whole_selection,
                media_state: p.media_state,
                content_match: p.content_match,
            });
        engine.watch_share.observe_reference_version_state(input);
    }));
}
