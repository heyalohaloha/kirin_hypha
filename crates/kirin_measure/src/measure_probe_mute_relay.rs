//! One exact POST-to-PRE receipt channel. Raw native data cannot mint receipts.
use super::{qualification::ApprovedProbeRoute, PostMuteProof, ProbeRunBinding};
use std::sync::atomic::{AtomicU64, Ordering};

pub struct ProbeMuteRelay {
    binding: ProbeRunBinding,
    rate: u32,
    timestamp: AtomicU64,
}

impl ProbeMuteRelay {
    /// Allocate off RT only for the same admitted route/owner trial.
    pub fn new(
        admission: &ApprovedProbeRoute,
        binding: ProbeRunBinding,
        rate: u32,
    ) -> Option<Self> {
        if !admission.covers_route(binding.trial().route) || !(8_000..=384_000).contains(&rate) {
            return None;
        }
        Some(Self {
            binding,
            rate,
            timestamp: AtomicU64::new(0),
        })
    }

    pub fn matches(&self, binding: ProbeRunBinding, rate: u32) -> bool {
        self.binding == binding && self.rate == rate
    }

    /// Exactly one POST producer. An absent/invalid receipt expires the relay.
    pub fn record_post(&self, binding: ProbeRunBinding, receipt: Option<PostMuteProof>) {
        if binding != self.binding {
            return;
        }
        let time = receipt
            .filter(|receipt| {
                receipt.route == self.binding.trial().route && receipt.sample_rate == self.rate
            })
            .map_or(0, |receipt| receipt.callback_ns);
        self.timestamp.store(time, Ordering::Release);
    }

    /// PRE still checks freshness, monotonicity and non-reuse on its callback.
    pub fn observed_by_pre(&self, binding: ProbeRunBinding) -> Option<PostMuteProof> {
        if binding != self.binding {
            return None;
        }
        let callback_ns = self.timestamp.load(Ordering::Acquire);
        (callback_ns != 0).then(|| {
            PostMuteProof::from_cleared_output(binding.trial().route, callback_ns, self.rate)
        })
    }
}
