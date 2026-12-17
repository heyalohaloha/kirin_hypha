//! Strictly bundled Reference-pane receipt with typed anonymous keys.
use super::*;
use kirin_measure::watch_link::ReferenceStateInput;

#[repr(C)]
pub struct KirinWatchReferenceStateV1 {
    revision: u64,
    keys: [u64; 5],
    cue_start: i64,
    cue_end: i64,
    song_end: i64,
    follow_offset_s: f64,
    sample_rate: u32,
    a_window_blocks: u32,
    role: u8,
    flags: u8,
    measure_state: u8,
    follow_mode: u8,
    view_names: [u8; 3],
    view_ready: [u8; 3],
    reserved: [u8; 2],
}
/// # Safety
/// Handle and non-null ABI packet must be live, aligned, readable, and synchronized.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_reference_state(
    handle: *mut KirinHyphaEngine,
    packet: *const KirinWatchReferenceStateV1,
    size: usize,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return;
        };
        let view = if size == size_of::<KirinWatchReferenceStateV1>() && aligned(packet) {
            unsafe { packet.as_ref() }
        } else {
            None
        };
        let input = view
            .filter(|p| {
                p.reserved == [0; 2]
                    && p.flags & !15 == 0
                    && p.measure_state <= 2
                    && p.follow_mode <= 3
            })
            .map(|p| ReferenceStateInput {
                revision: p.revision,
                keys: p.keys,
                role: p.role,
                label_allowed: p.flags & 1 != 0,
                cue_selected: p.flags & 2 != 0,
                loop_known: p.flags & 4 != 0,
                loop_enabled: p.flags & 8 != 0,
                measure_state: p.measure_state,
                sample_rate: p.sample_rate,
                cue: [p.cue_start, p.cue_end],
                song_end: p.song_end,
                follow_mode: p.follow_mode,
                follow_offset_s: p.follow_offset_s,
                a_window_blocks: p.a_window_blocks,
                view_names: p.view_names,
                view_ready: p.view_ready,
            });
        engine.watch_share.observe_reference_state(input);
    }));
}
