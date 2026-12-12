//! Compare transport increments from the last admitted PRE/POST observation.
use super::PostSession;
use crate::spectrum_runtime::{SpectrumHistory, SpectrumLapOrigin};

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
struct Side {
    transport: SpectrumLapOrigin,
    selection_generation: u64,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(super) struct LapPair {
    post: Side,
    pre: Side,
}

impl LapPair {
    pub(super) fn observe(post: &SpectrumHistory, pre: &SpectrumHistory) -> Option<Self> {
        let side = |history: &SpectrumHistory| {
            Some(Side {
                transport: history.lap_origin()?,
                selection_generation: history.newest()?.generation,
            })
        };
        Some(Self {
            post: side(post)?,
            pre: side(pre)?,
        })
    }

    /// An observed wrap cannot establish the first shared occurrence from
    /// two independently started counters.
    pub(super) fn has_observed_wrap(self) -> bool {
        self.post.transport.lap != 0 || self.pre.transport.lap != 0
    }

    pub(super) fn both_fresh_unwrapped_from(self, previous: Self) -> bool {
        !self.has_observed_wrap()
            && self.post.transport.origin != previous.post.transport.origin
            && self.pre.transport.origin != previous.pre.transport.origin
    }

    /// A new sender-local origin marks a rebuild even when its ordinal is still zero.
    pub(super) fn origin_changed_from(self, previous: Self) -> bool {
        self.post.transport.origin != previous.post.transport.origin
            || self.pre.transport.origin != previous.pre.transport.origin
    }

    pub(super) fn advances_equally_from(self, previous: Self) -> bool {
        let advance = |newest: Side, prior: Side| {
            if newest.selection_generation != prior.selection_generation
                || newest.transport.origin != prior.transport.origin
                || newest.transport.lap == u64::MAX
            {
                return None;
            }
            newest.transport.lap.checked_sub(prior.transport.lap)
        };
        advance(self.post, previous.post)
            .zip(advance(self.pre, previous.pre))
            .is_some_and(|(post, pre)| post == pre)
    }
}

/// Both exact producers have demonstrably emitted a new, unwrapped window
/// under the current request. Neither old origin can confirm a handover.
pub(in crate::spectrum_exchange) fn spectrum_pair_has_fresh_unwrapped_windows(
    session: &PostSession,
    local: Option<&SpectrumHistory>,
    remote: Option<&SpectrumHistory>,
) -> bool {
    let Some((post, pre)) = local.zip(remote) else {
        return false;
    };
    let Some(previous) = session.spectrum_wrap.and_then(|window| window.observed) else {
        return false;
    };
    LapPair::observe(post, pre).is_some_and(|current| current.both_fresh_unwrapped_from(previous))
        && post.newest().zip(pre.newest()).is_some_and(|(post, pre)| {
            post.presentation_end_samples == pre.presentation_end_samples
                && post.compatible_with(pre)
        })
}
