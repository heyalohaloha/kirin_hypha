//! Read current absolute M/S/I and the independent admitted PRE/POST pair on the same owner.
use super::*;
use kirin_measure::watch_link::ReferenceLuDetailInput;

#[repr(C)]
pub struct KirinWatchReferenceLuDetailV1 {
    revision: u64,
    follow_sample: i64,
    follow_rate: u32,
    role: u8,
    zero_scope: u8,
    window: u8,
    reserved: u8,
    zero_lufs: f64,
    band: [f64; 3],
    follow: [f64; 2],
}

/// # Safety
/// Non-null inputs must be a current synchronized engine and the matching ABI packet.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_reference_lu_detail(
    handle: *mut KirinHyphaEngine,
    payload: *const KirinWatchReferenceLuDetailV1,
    size: usize,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return;
        };
        let data = (size == std::mem::size_of::<KirinWatchReferenceLuDetailV1>())
            .then(|| unsafe { payload.as_ref() })
            .flatten()
            .filter(|p| p.reserved == 0)
            .map(|p| {
                let scope = (engine.heartbeat_live()
                    && !engine.is_recording()
                    && engine.signal_state_abi() == KIRIN_SIGNAL_STATE_ACTIVE)
                    .then(|| engine.poll_meter_session())
                    .flatten()
                    .filter(|s| {
                        matches!(s.layout.channel_count(), 1 | 2)
                            && s.state == kirin_measure::meter_session::MeterSessionState::Active
                            && s.current.computed
                            && !crate::observatory_progress::stalled_meter(
                                engine,
                                s,
                                KIRIN_SIGNAL_STATE_ACTIVE,
                            )
                    });
                let levels = scope.as_ref().map_or([None; 3], |s| {
                    [s.current.lufs_m, s.current.lufs_s, s.summary.lufs_i]
                });
                let pair = scope
                    .as_ref()
                    .and_then(|s| level::watch_time_pair(engine, s))
                    .and_then(|pair| {
                        let delta = pair.delta.get(usize::from(p.window)).copied().flatten();
                        (p.window < 2 && delta.is_some()).then_some((pair, delta))
                    });
                ReferenceLuDetailInput {
                    revision: p.revision,
                    role: p.role,
                    zero_scope: p.zero_scope,
                    picked_window: p.window,
                    zero_lufs: p.zero_lufs,
                    set_band: p.band,
                    follow: p.follow,
                    follow_rate: p.follow_rate,
                    follow_sample: (p.follow_sample >= 0).then_some(p.follow_sample),
                    levels,
                    pair,
                }
            });
        engine.watch_share.observe_reference_lu_detail(data);
    }));
}
