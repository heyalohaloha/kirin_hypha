//! POST diagnostics cannot be relayed to PRE as permission to emit.
use kirin_measure::{
    measure_probe_gate::Route,
    measure_probe_post_mute::{PostMuteStatus, PostOutputReceipt},
};

pub(in super::super) struct PostBlockReport {
    pub(in super::super) status: PostMuteStatus,
    pub(in super::super) captured: bool,
    pub(in super::super) confirmed_clear: bool,
    /// What the endpoint keeps after this block: see `post_hold`. With `DONE`
    /// the command has ended its own mute, also on a block it did not clear.
    pub(in super::super) release: u32,
}
impl PostBlockReport {
    pub(in super::super) fn status_only(receipt: PostOutputReceipt) -> Self {
        Self {
            status: receipt.status,
            captured: false,
            confirmed_clear: false,
            release: 0,
        }
    }
    pub(in super::super) fn released(receipt: PostOutputReceipt, release: u32) -> Self {
        Self {
            release,
            ..Self::status_only(receipt)
        }
    }
    pub(in super::super) fn observed(
        receipt: PostOutputReceipt,
        captured: bool,
        (route, rate, at): (Option<Route>, Option<u32>, Option<u64>),
    ) -> Self {
        let confirmed_clear = route
            .zip(rate)
            .zip(at)
            .is_some_and(|((route, rate), at)| receipt.confirms_cleared_callback(route, rate, at));
        Self {
            status: receipt.status,
            captured,
            confirmed_clear,
            release: 0,
        }
    }
}
