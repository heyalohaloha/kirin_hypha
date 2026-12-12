//! Compare transport increments from the last admitted PRE/POST observation.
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
