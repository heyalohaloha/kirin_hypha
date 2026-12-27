// Internal worker-only entry. The cancel token is independent of the Rust owner.
use super::{KirinSignalTrialOwner, Prepared};
use std::{
    panic::{catch_unwind, AssertUnwindSafe},
    ptr,
    sync::atomic::{AtomicBool, Ordering},
};
#[no_mangle]
pub extern "C" fn kirin_hypha_stage_cancel_create() -> *mut AtomicBool {
    catch_unwind(|| Box::into_raw(Box::new(AtomicBool::new(false)))).unwrap_or(std::ptr::null_mut())
}
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_stage_cancel_set(token: *mut AtomicBool, value: u8) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if let Some(flag) = unsafe { token.as_ref() } {
            flag.store(value != 0, Ordering::Release);
        }
    }));
}
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_stage_cancel_destroy(token: *mut AtomicBool) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if !token.is_null() {
            drop(unsafe { Box::from_raw(token) });
        }
    }));
}
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_product_next_cancelable(
    owner: *mut KirinSignalTrialOwner,
    spec: *const Prepared,
    bytes: u32,
    observation: u8,
    token: *const AtomicBool,
) -> *mut KirinSignalTrialOwner {
    catch_unwind(AssertUnwindSafe(|| {
        if token.is_null() {
            return ptr::null_mut();
        }
        unsafe {
            kirin_measure::measure_cancel::with_token(token, || {
                if kirin_measure::measure_cancel::cancelled() {
                    return ptr::null_mut();
                }
                let result = super::kirin_hypha_product_next(owner, spec, bytes, observation);
                if kirin_measure::measure_cancel::cancelled() {
                    if !result.is_null() {
                        super::super::native::kirin_hypha_signal_trial_destroy(result);
                    }
                    return ptr::null_mut();
                }
                result
            })
        }
    }))
    .unwrap_or(std::ptr::null_mut())
}

/// Tests only: sets a stop mark just past the last check inside a step.
#[cfg(test)]
pub(super) mod test_mark {
    use std::{
        cell::Cell,
        sync::atomic::{AtomicBool, Ordering},
    };
    thread_local! {
        static ARMED: Cell<Option<&'static AtomicBool>> = const { Cell::new(None) };
    }
    pub(in super::super) fn arm(flag: Option<&'static AtomicBool>) {
        ARMED.set(flag);
    }
    pub(in super::super) fn after_last_check() {
        if let Some(flag) = ARMED.take() {
            flag.store(true, Ordering::Release);
        }
    }
}
