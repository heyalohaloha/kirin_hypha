//! Display only: retain a fresh local POST on a nonblocking history miss.
use super::*;

#[allow(clippy::too_many_arguments)]
pub(super) fn retain(
    coordinator: &SpectrumCoordinator,
    current: &mut PostSession,
    busy: Option<crate::spectrum_runtime::SnapshotIdentity>,
    read_started_at: Instant,
    clock_revision: u64,
    stateful_token: (u64, u64),
    now: Instant,
    spectrum_gap: SpectrumViewStatus,
) -> bool {
    if let Some(previous) = busy.and_then(|identity| {
        current
            .post_spectrum_receipt
            .and_then(|r| r.window)
            .filter(|window| {
                window.valid
                    && window.identity == identity
                    && window.clock_revision == clock_revision
                    && coordinator
                        .runtime
                        .current_local_render_spectrum(window.identity)
                    && now.saturating_duration_since(window.written_at) < PRESENTATION_HOLD
                    && coordinator.runtime.analysis_clock_token() == stateful_token
            })
    }) {
        if coordinator.retain_post_spectrum_on_busy(previous, spectrum_gap) {
            current.post_spectrum_receipt = Some(PostSpectrumReceipt {
                read_started_at,
                window: Some(previous),
            });
            return true;
        }
    }
    false
}

pub(super) fn is_fresh_local(
    coordinator: &SpectrumCoordinator,
    history: &SpectrumHistory,
    receipt: Option<PostSpectrumReceipt>,
    stateful_token: (u64, u64),
    now: Instant,
) -> bool {
    let live_lap = coordinator.runtime.spectrum_transport_lap();
    coordinator.runtime.analysis_clock_token() == stateful_token
        && coordinator.runtime.low_history_is_current(history)
        && receipt.and_then(|read| read.window).is_some_and(|window| {
            coordinator
                .runtime
                .current_local_render_spectrum(window.identity)
                && now.saturating_duration_since(window.written_at) < PRESENTATION_HOLD
        })
        && (live_lap == 0
            || history
                .transport_lap()
                .is_some_and(|lap| lap == live_lap || lap.checked_add(1) == Some(live_lap)))
}
