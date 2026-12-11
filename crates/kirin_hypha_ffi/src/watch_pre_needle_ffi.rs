//! Independent PRE baseline state and live POST display of the exact PRE reference metric.
use super::*;
use kirin_measure::watch_link::PreNeedleInput;

/// # Safety
/// Non-null handle is live and synchronized by the message-thread caller.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_pre_needle(
    handle: *mut KirinHyphaEngine,
    face: u8,
    status: u8,
    revision: u64,
    post: bool,
    live: bool,
    display_pre_db: f64,
    display_window_pending: bool,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return;
        };
        if !matches!(face, 2..=4) || (post && face == 4) {
            engine.watch_share.observe_pre_needle(None);
            return;
        }
        let scope =
            (post && status == 2 && live && engine.heartbeat_live() && !engine.is_recording())
                .then(|| engine.poll_meter_session())
                .flatten();
        let exact = scope.as_ref().and_then(|snapshot| {
            level::paired_boundary_values(engine, snapshot)
                .ok()
                .flatten()
        });
        let proof = exact.filter(|p| p.until > Instant::now());
        let proved_display = proof.and_then(|p| {
            let (own, delta) = if face == 2 {
                (p.own.0[3], p.difference.0[3])
            } else {
                (p.own.1, p.difference.1)
            };
            let pre = own? - delta?;
            (display_pre_db.is_finite()
                && pre.is_finite()
                && (pre - display_pre_db).abs() < 0.000_001)
                .then_some(pre)
        });
        // A local baseline can still be shown without a qualified PRE/POST
        // publication. Its generation must not masquerade as a paired observation.
        let proved_scope = proof.and(scope.as_ref());
        engine.watch_share.observe_pre_needle(Some(PreNeedleInput {
            face,
            status,
            reference_revision: revision,
            post,
            epoch: proved_scope.map(|s| s.measurement_epoch),
            generation: proved_scope.map(|s| s.generation),
            until: proof.map(|p| p.until),
            pre_now_db: proved_display,
            psr_preparing: display_window_pending
                && proof.is_some_and(|p| p.reference_window_pending),
        }));
    }));
}
