//! Admits editor choices only; the Watch writer reads numerical meter facts itself.
use super::*;
use kirin_measure::watch_link::MeterDetailPrefs;

/// # Safety
/// The handle must be live and synchronized with host replacement.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_meter_detail(
    handle: *mut KirinHyphaEngine,
    epoch: u64,
    generation: u64,
    observed: u64,
    context: u8,
    scale: u8,
    vu_zero: i8,
    maximum: bool,
    coverage_pending: bool,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return;
        };
        let choices = (engine.heartbeat_live() && !engine.is_recording() && epoch != 0).then_some(
            MeterDetailPrefs {
                epoch,
                generation,
                observed,
                context,
                scale,
                vu_zero,
                maximum,
                coverage_pending,
            },
        );
        engine.watch_share.observe_meter_detail_prefs(choices);
    }));
}
