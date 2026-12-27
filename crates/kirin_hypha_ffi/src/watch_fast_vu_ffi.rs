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

/// Register before playback, in place of the worker-only clock.
/// # Safety
/// Handle is null or live. The function must remain callable on concurrent
/// audio and Watch threads for the engine lifetime, without allocation,
/// waiting, locks or IO. It returns the callback ingress clock in nanoseconds.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_vu_bind_realtime_clock(
    handle: *const KirinHyphaEngine,
    clock: Option<extern "C" fn() -> u64>,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        // SAFETY: The caller maintains the engine across registration.
        if let (Some(engine), Some(clock)) = (unsafe { handle.as_ref() }, clock) {
            engine.watch_share.bind_live_vu_realtime_clock(clock);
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

/// Retire the tap on an explicit stopped host callback.
/// # Safety
/// Serialized audio callback only. The handle must be null or stay live.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_vu_stopped(
    handle: *const KirinHyphaEngine,
    started_ns: u64,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        // SAFETY: The caller owns the handle across the audio callback.
        if let Some(engine) = unsafe { handle.as_ref() } {
            engine.watch_share.publish_live_vu_stop(started_ns);
        }
    }));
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

/// Publish a bounded display-only batch from one real, serialized callback.
/// # Safety
/// Handle follows the old API; when count > 0, points is a live aligned array of
/// 5*count int32 values for this call. The engine never retains that pointer.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_vu_publish_batch(
    handle: *const KirinHyphaEngine,
    started_ns: u64,
    channels: u8,
    left: f64,
    right: f64,
    left_velocity: f64,
    right_velocity: f64,
    ahead_seconds: f64,
    batch_started_ns: u64,
    points: *const i32,
    count: u8,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if let Some(engine) = unsafe { handle.as_ref() } {
            let count = usize::from(count);
            let points = if (1..=8).contains(&count) && !points.is_null() {
                // SAFETY: The C header and caller maintain alignment/lifetime and bound.
                unsafe { std::slice::from_raw_parts(points.cast::<[i32; 5]>(), count) }
            } else {
                &[]
            };
            engine.watch_share.publish_live_vu_batch(
                started_ns,
                channels,
                [left, right, left_velocity, right_velocity, ahead_seconds],
                batch_started_ns,
                points,
            );
        }
    }));
}

/// # Safety
/// Serialized audio callback only. The engine is live or null. Valid non-null
/// arrays are initialized, aligned and readable for this call only.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_vu_publish_checkpoints(
    handle: *const KirinHyphaEngine,
    generation: u64,
    callback_ns: u64,
    first_frame: u64,
    frames: u32,
    rate: u32,
    channels: u8,
    points: *const [[i32; 5]; 49],
    end: *const [i32; 4],
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        use kirin_measure::watch_link::LiveVuCheckpoints;
        // SAFETY: The same lifetime/serialization as the existing v1 callback.
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return;
        };
        let packet = if generation != 0
            && callback_ns != 0
            && matches!(frames, 16384 | 32768)
            && matches!(rate, 44100 | 48000 | 96000)
            && matches!(channels, 1 | 2)
            && first_frame <= i64::MAX as u64 - u64::from(frames)
            && !points.is_null()
            && !end.is_null()
        {
            Some(LiveVuCheckpoints {
                generation,
                callback_ns,
                first_frame,
                frames,
                rate,
                channels,
                // SAFETY: arrays have the fixed shape above; copied, never retained.
                points: unsafe { *points },
                end: unsafe { *end },
            })
        } else {
            None
        };
        // Stack value and the pre-existing atomic storage only. No writer work here.
        engine
            .watch_share
            .publish_live_vu_checkpoints(packet.as_ref());
    }));
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn missing_watch_handle_is_inactive_and_publish_is_a_noop() {
        let missing = std::ptr::null();
        // SAFETY: The API allows a null handle for these calls.
        unsafe {
            kirin_hypha_watch_vu_bind_clock(missing, None);
            kirin_hypha_watch_vu_bind_realtime_clock(missing, None);
            kirin_hypha_watch_vu_stopped(missing, 123);
            assert_eq!(kirin_hypha_watch_vu_wanted(missing), 0);
            kirin_hypha_watch_vu_publish(missing, 123, 2, 0.25, 0.4, 0.0, 0.0, 0.01);
        }
    }
}
