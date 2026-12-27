/// No audio pointers or shape-dependent observations. Only the same serial
/// POST owner may progress its already-revoked output fence. 1 clears this
/// block, 0 means the previous fence is gone.
/// # Safety
/// One serial callback owns the live port.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_signal_post_rt_release_only(
    port: *mut KirinSignalPostRt,
    frames: u32,
) -> u8 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        let Some(port) = (unsafe { port.as_mut() }) else {
            return PASSIVE;
        };
        let (status, marks) = post_release_only(&mut port.port, frames);
        port.released = marks;
        status
    }))
    .unwrap_or(WROTE_OR_MUTED)
}

/// # Safety
/// The same serial POST callback, immediately after its block. Non-zero only
/// when that block released the command; pass it on to `post_hold_block`.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_signal_post_rt_released(
    port: *const KirinSignalPostRt,
) -> u32 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        unsafe { port.as_ref() }.map_or(0, |port| port.released)
    }))
    .unwrap_or(0)
}

/// The endpoint's hold has let this output go (`post_hold_starts_block`): the
/// command ends before anything of this block is heard. Its next call passes.
/// # Safety
/// One serial POST callback owns the live port.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_signal_post_rt_end(port: *mut KirinSignalPostRt) {
    let _ = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        if let Some(port) = unsafe { port.as_mut() } {
            end_post(&mut port.port);
        }
    }));
}
