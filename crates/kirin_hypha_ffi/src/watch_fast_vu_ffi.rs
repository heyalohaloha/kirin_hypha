use crate::KirinHyphaEngine;
use std::panic::{catch_unwind, AssertUnwindSafe};

/// Non-audio, installed once for the lifetime of the host engine.
/// # Safety
/// The handle must be null or live for this call; the clock must be callable
/// on the Watch worker for the lifetime of its registration.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_vu_bind_clock(
    handle: *const KirinHyphaEngine,
    clock: Option<extern "C" fn() -> u64>,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        // SAFETY: The caller keeps a non-null engine live until this call returns.
        if let (Some(engine), Some(clock)) = (unsafe { handle.as_ref() }, clock) {
            engine.watch_share.bind_live_vu_clock(clock);
        }
    }));
}

/// # Safety
/// As with the existing measurement ingress, the handle must be null or live.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_vu_wanted(handle: *const KirinHyphaEngine) -> u8 {
    catch_unwind(AssertUnwindSafe(|| {
        // SAFETY: The caller synchronizes the non-null handle against retirement.
        unsafe { handle.as_ref() }.map_or(0, |engine| u8::from(engine.watch_share.live_vu_wanted()))
    }))
    .unwrap_or(0)
}

/// # Safety
/// Use only the serialized audio callback; the handle must be null or stay live.
/// The parameters follow the fixed C header; they are not a Rust options object.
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
    let _ = catch_unwind(AssertUnwindSafe(|| {
        // SAFETY: The caller owns the handle across the audio callback.
        if let Some(engine) = unsafe { handle.as_ref() } {
            engine.watch_share.publish_live_vu(
                started_ns,
                channels,
                [left, right, left_velocity, right_velocity, ahead_seconds],
            );
        }
    }));
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn missing_watch_handle_is_inactive_and_publish_is_a_noop() {
        let missing = std::ptr::null();
        // SAFETY: The API allows a null handle for all three calls.
        unsafe {
            kirin_hypha_watch_vu_bind_clock(missing, None);
            assert_eq!(kirin_hypha_watch_vu_wanted(missing), 0);
            kirin_hypha_watch_vu_publish(missing, 123, 2, 0.25, 0.4, 0.0, 0.0, 0.01);
        }
    }
}
