use crate::KirinHyphaEngine;

/// Non-audio, installed once for the lifetime of the host engine.
/// # Safety
/// The clock code and handle must outlive Watch publication.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_vu_bind_clock(
    handle: *const KirinHyphaEngine,
    clock: Option<extern "C" fn() -> u64>,
) {
    if let (Some(engine), Some(clock)) = (unsafe { handle.as_ref() }, clock) {
        engine.watch_share.bind_live_vu_clock(clock);
    }
}

/// # Safety
/// As with the existing measurement ingress, the resolved handle must stay live.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_vu_wanted(handle: *const KirinHyphaEngine) -> u8 {
    unsafe { handle.as_ref() }.map_or(0, |engine| u8::from(engine.watch_share.live_vu_wanted()))
}

/// # Safety
/// Only the serialized audio callback uses this function; handle as for push_samples.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_vu_publish(
    handle: *const KirinHyphaEngine,
    started_ns: u64,
    channels: u8,
    left: f64,
    right: f64,
    left_velocity: f64,
    right_velocity: f64,
    ahead_seconds: f64,
) {
    if let Some(engine) = unsafe { handle.as_ref() } {
        engine.watch_share.publish_live_vu(
            started_ns,
            channels,
            [left, right, left_velocity, right_velocity, ahead_seconds],
        );
    }
}
