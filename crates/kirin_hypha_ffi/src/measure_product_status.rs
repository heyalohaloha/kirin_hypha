//! POST service status reads for the SIGNAL product: marker change, the
//! pending-body wait and the current stage. None of them grants permission.

use super::*;

/// # Safety
/// Exclusive service path, after reclamation. This is a terminal reason,
/// never a substitute for a valid read, an authorisation or a delay value.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_product_marker_changed(
    owner: *const KirinSignalTrialOwner,
) -> bool {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        (unsafe { owner.as_ref() })
            .and_then(|o| o.product.as_ref())
            .is_some_and(|p| p.phase.origin.changed)
    }))
    .unwrap_or(false)
}

/// # Safety
/// The previously reclaimed pilot remains inactive while the POST UI
/// requests a separate action. Only the owning POST service may call.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_product_waiting(owner: *const KirinSignalTrialOwner) -> bool {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        let Some(o) = (unsafe { owner.as_ref() }) else {
            return false;
        };
        !o.control.stopped
            && o.product
                .as_ref()
                .and_then(|p| p.phase.pending_body.as_ref())
                .is_some_and(|(_, _, t)| t.elapsed() < Duration::from_secs(180))
    }))
    .unwrap_or(false)
}

/// # Safety
/// POST's exclusive service path. UI reporting never grants permission.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_product_stage(
    owner: *const KirinSignalTrialOwner,
    ordinal: *mut u8,
    limit: *mut i16,
) -> bool {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if ordinal.is_null() || limit.is_null() || !limit.is_aligned() {
            return false;
        }
        let Some(data) = (unsafe { owner.as_ref() }).and_then(|o| o.product.as_ref()) else {
            return false;
        };
        let trial = data.binding.trial();
        unsafe {
            ordinal.write(trial.ordinal);
            limit.write(trial.peak_cdbfs);
        }
        true
    }))
    .unwrap_or(false)
}
