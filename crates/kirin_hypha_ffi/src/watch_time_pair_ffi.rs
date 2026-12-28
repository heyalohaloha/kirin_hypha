//! Non-RT transport of already-admitted TIME and W5 facts.
use super::*;

/// Non-RT Watch projection from the same matched observation used by TIME.
/// # Safety
/// Non-null pointers must reference a live synchronized engine and the optional admitted W5 packet.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_time_pair_proof(
    handle: *mut KirinHyphaEngine,
    live: bool,
    native_block: u8,
    w5: *const w5_level::KirinW5LevelDelta,
    w5_endpoint: i64,
    pdc_samples: u32,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return;
        };
        let carried_at = std::time::Instant::now();
        let live = live && native_block <= 2 && engine.heartbeat_live() && !engine.is_recording();
        let proof = (live && native_block == 0)
            .then(|| {
                engine
                    .poll_meter_session()
                    .and_then(|snapshot| level::watch_time_pair(engine, &snapshot))
            })
            .flatten();
        let latency = (live && native_block == 0 && pdc_samples > 0)
            .then(|| {
                unsafe { w5.as_ref() }
                    .and_then(|w| w5_level::watch_timing(w, w5_endpoint, pdc_samples, carried_at))
            })
            .flatten();
        engine
            .watch_share
            .observe_time_pair_proof(live, native_block, proof, latency);
    }));
}
