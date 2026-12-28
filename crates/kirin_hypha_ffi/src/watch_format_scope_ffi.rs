//! Host format invalidation only, never audio processing.
use super::*;

/// # Safety
/// The caller holds the live handle against replacement and is not processing audio.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_retire_format_observations(
    handle: *mut KirinHyphaEngine,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        if let Some(engine) = unsafe { handle.as_ref() } {
            engine.watch_share.retire_format_observations();
        }
    }));
}
