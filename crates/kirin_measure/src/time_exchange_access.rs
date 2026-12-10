//! Cached TIME acquisition. This UI path never discovers, reads, publishes or joins files.
use super::*;
use std::sync::atomic::AtomicU64;

impl MeterDeltaHistoryExchange {
    pub fn set_pair_authority_revision(&self, revision: u64) {
        // A delayed IO tick must not revive a revision retired by a newer selection.
        // This is a retirement high-water mark; proof admission still requires exact equality.
        self.time_authority.fetch_max(revision, Ordering::AcqRel);
    }

    pub fn time_authority_revision(&self) -> u64 {
        self.time_authority.load(Ordering::Acquire)
    }

    pub fn time_post_span_token(&self) -> u64 {
        self.time_post_span.load(Ordering::Acquire)
    }

    /// The PRE meter progress (observed frames) of the latest PRE publication this POST read.
    /// None while the comparison is busy or no PRE is bound; never blocks the UI thread.
    pub fn comparison_pre_observed(&self) -> Option<u64> {
        let delta = self.delta.try_lock().ok()?;
        delta.pair_key()?.post_binding.as_ref()?;
        delta.time.pre_observed()
    }

    /// Non-RT read of paired momentary loudness, or no frame while the shared cache is busy.
    pub fn paired_sound_window(
        &self,
        binding_revision: u64,
        span: crate::meter_session::TimeSourceSpan,
        cutoff: u64,
    ) -> Option<Vec<SoundPairPoint>> {
        let delta = self.delta.try_lock().ok()?;
        let binding = delta.pair_key()?.post_binding.as_ref()?;
        if binding.generation != binding_revision
            || binding_revision != self.time_authority_revision()
        {
            return None;
        }
        Some(delta.time.sound_window(span, cutoff))
    }

    pub fn time_comparison(
        &self,
        resolution: MeterHistoryResolution,
        lower: u64,
        cutoff: u64,
        capacity: usize,
    ) -> Option<Result<Option<TimeComparisonView>, crate::meter_history::TimeHistoryCountOverflow>>
    {
        let delta = self.delta.try_lock().ok()?;
        let Some(pair) = delta.pair_key() else {
            return Some(Ok(None));
        };
        let Some(binding) = pair.post_binding.as_ref() else {
            return Some(Ok(None));
        };
        if binding.generation != self.time_authority_revision() {
            return Some(Ok(None));
        }
        Some(delta.time.view(
            pair,
            delta.time_history.as_deref(),
            resolution,
            lower,
            cutoff,
            capacity,
        ))
    }
}

pub(super) fn initial_span(session: &Arc<Mutex<MeterSession>>) -> Arc<AtomicU64> {
    lock_recover(session).time_span_token()
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn comparison_mutex_contention_is_no_frame_but_absent_pair_is_a_readable_missing_fact() {
        let session = Arc::new(Mutex::new(
            MeterSession::new(48_000, crate::channel_layout::ChannelLayout::stereo()).unwrap(),
        ));
        let exchange = MeterDeltaHistoryExchange::new(48_000, session);
        let guard = exchange.delta.lock().unwrap();
        assert!(exchange
            .time_comparison(MeterHistoryResolution::Hz10, 0, 0, 0)
            .is_none());
        drop(guard);
        assert!(matches!(
            exchange.time_comparison(MeterHistoryResolution::Hz10, 0, 0, 0),
            Some(Ok(None))
        ));
    }
}
