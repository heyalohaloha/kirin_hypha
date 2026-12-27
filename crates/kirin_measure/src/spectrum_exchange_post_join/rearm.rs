//! Clock admission for the perceptual join and the joined-request re-arm.
use super::*;

pub(super) fn perceptual_clock_admission(
    pre: Option<SpectrumClockKind>,
    post: Option<SpectrumClockKind>,
) -> (bool, bool) {
    match (pre, post) {
        (Some(_), None) => (true, false),
        (Some(pre), Some(post)) => (false, pre != post),
        (None, _) => (false, false),
    }
}

impl SpectrumCoordinator {
    // Caller holds the same live POST session lock. No old receipt crosses
    // the new request ID, and no re-arm by itself produces a difference.
    pub(super) fn rearm_joined_spectrum_request(&self, current: &mut PostSession) {
        self.restart_session_runtimes(AnalysisViewMode::Spectrum);
        current.request_id = Uuid::new_v4();
        current.last_renewed = None;
        current.last_renewal_attempt = None;
        current.started_at = None;
        current.last_presented_at = None;
        current.last_presented_end_samples = None;
        current.post_spectrum_receipt = None;
        current.spectrum_wrap = None;
        current.spectrum_first_lap = None;
        self.store_spectrum_view(SpectrumViewStatus::WarmingUp, None, None);
    }
}
