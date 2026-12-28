//! One recovery decision per modern FREQ observation.
use super::{lap::spectrum_pair_has_fresh_unwrapped_windows, spectrum_pair_stream_rebuilt};
use crate::spectrum_exchange::PostSession;
use crate::spectrum_runtime::SpectrumHistory;

pub(in crate::spectrum_exchange) enum SpectrumHandover {
    Keep,
    FreshPair,
    Rearm,
}

pub(in crate::spectrum_exchange) fn spectrum_handover(
    session: &PostSession,
    post_clock_rebuilt: bool,
    post: Option<&SpectrumHistory>,
    pre: Option<&SpectrumHistory>,
) -> SpectrumHandover {
    if session.spectrum_wrap.is_none()
        || !(post_clock_rebuilt || spectrum_pair_stream_rebuilt(session, post, pre))
    {
        return SpectrumHandover::Keep;
    }
    if post
        .zip(pre)
        .is_some_and(|(post, pre)| spectrum_pair_has_fresh_unwrapped_windows(session, post, pre))
    {
        return SpectrumHandover::FreshPair;
    }
    SpectrumHandover::Rearm
}

#[cfg(test)]
pub(in crate::spectrum_exchange) fn store_joined_spectrum(
    coordinator: &super::SpectrumCoordinator,
    session: &mut PostSession,
    now: std::time::Instant,
    local: Option<&SpectrumHistory>,
    remote: Option<&SpectrumHistory>,
) {
    super::store_joined_spectrum_at_boundary(
        coordinator,
        session,
        now,
        local,
        remote,
        false,
        coordinator.runtime.analysis_clock_token(),
    );
}
