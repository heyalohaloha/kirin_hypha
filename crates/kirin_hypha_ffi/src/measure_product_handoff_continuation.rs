/// # Safety
/// Only called with the sole control owner after publication preparation.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_product_continuation(
    owner: *const KirinSignalTrialOwner,
) -> u64 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        unsafe { owner.as_ref() }
            .and_then(|o| o.product.as_ref())
            .map_or(0, ProductCapture::continuation)
    }))
    .unwrap_or(0)
}
