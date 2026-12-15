//! C ABI for the non-RT MEASURE owner.
use super::*;

/// Call once on the POST processor's non-RT service path.
#[no_mangle]
pub extern "C" fn kirin_hypha_measure_display_owner_create() -> *mut KirinMeasureDisplayOwner {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        MeasureResultAdapter::new().map_or(std::ptr::null_mut(), |adapter| {
            Box::into_raw(Box::new(KirinMeasureDisplayOwner {
                adapter,
                files: MeasureFileRequests::default(),
                auto_file: Default::default(),
                ab_slots: Default::default(),
                pending: None,
                sound_key: None,
            }))
        })
    }))
    .unwrap_or(std::ptr::null_mut())
}

/// # Safety
/// A non-null pointer must come from create and have no outstanding calls.
/// This consumes it exactly once, outside the audio thread.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_measure_display_owner_destroy(
    owner: *mut KirinMeasureDisplayOwner,
) {
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if !owner.is_null() {
            drop(unsafe { Box::from_raw(owner) });
        }
    }));
}

/// # Safety
/// A non-null pointer must be the live handle returned by create, exclusively
/// borrowed for this non-RT call. The worker can only own the one-shot endpoint.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_measure_display_owner_service(
    owner: *mut KirinMeasureDisplayOwner,
) {
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if let Some(owner) = unsafe { owner.as_mut() } {
            owner.receive_terminal();
        }
    }));
}

/// Read the owner status on the non-RT UI/service thread without starting anything.
///
/// # Safety
/// If non-null, owner must be the live handle and not concurrently mutated.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_measure_display_owner_state(
    owner: *const KirinMeasureDisplayOwner,
) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        // Keep codes in sync with the local view constants in kirin_hypha_ffi.h.
        match unsafe { owner.as_ref() }.map(KirinMeasureDisplayOwner::display_state) {
            None => 0,
            Some(RunState::Idle) => 1,
            Some(RunState::Pending(_)) => 2,
            Some(RunState::Stopping(_)) => 3,
            Some(RunState::Partial(_)) => 4,
            Some(RunState::Cancelled(_)) => 5,
            Some(RunState::Failed(_, _)) => 6,
            Some(RunState::Ready(_)) => 7,
        }
    }))
    .unwrap_or(0)
}
