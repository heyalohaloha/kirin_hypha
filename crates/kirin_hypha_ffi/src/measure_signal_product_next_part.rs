/// # Safety
/// Exclusive POST caller after both RT ports quiesced, same exact route. No C++ handle to PRE.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_product_next(
    owner: *mut KirinSignalTrialOwner,
    spec: *const Prepared,
    bytes: u32,
    observation: u8,
) -> *mut KirinSignalTrialOwner {
    catch_unwind(AssertUnwindSafe(|| {
        if bytes as usize != size_of::<Prepared>()
            || spec.is_null()
            || !spec.is_aligned()
            || owner.is_null()
        {
            return ptr::null_mut();
        }
        if unsafe { super::native::kirin_hypha_signal_trial_reclaimed(owner) } == 0 {
            return ptr::null_mut();
        }
        next_stage(
            unsafe { &mut *owner },
            unsafe { &*spec },
            WitnessObservation::from_wire(observation),
        )
        .map_or(ptr::null_mut(), Box::into_raw)
    }))
    .unwrap_or(std::ptr::null_mut())
}
