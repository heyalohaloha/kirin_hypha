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

    /// PRE span, run and observed frames from the latest valid publication this POST read.
    /// None while busy, unbound, or awaiting the newly selected pair; never blocks the UI.
    pub fn comparison_pre_progress(
        &self,
    ) -> Option<(crate::meter_session::TimeSourceSpan, u64, u64)> {
        let delta = self.delta.try_lock().ok()?;
        let binding = delta.pair_key()?.post_binding.as_ref()?;
        if binding.generation != self.time_authority_revision() {
            return None;
        }
        // Even the wait hint must describe the live POST span. A reset can
        // precede the next IO update while leaving the old PRE progress cached.
        let post_token = self.time_post_span_token();
        let progress = delta.time.pre_progress(post_token)?;
        (binding.generation == self.time_authority_revision()
            && post_token == self.time_post_span_token())
        .then_some(progress)
    }

    /// Non-RT read of paired momentary loudness, or no frame while the shared cache is busy.
    pub fn paired_sound_window(
        &self,
        expected: &TimeComparisonView,
        cutoff: u64,
    ) -> Option<Vec<SoundPairPoint>> {
        let delta = self.delta.try_lock().ok()?;
        let pair = delta.pair_key()?;
        let binding = pair.post_binding.as_ref()?;
        let project = pair.instance_dir.parent()?.file_name()?.to_str()?;
        if binding.generation != expected.binding_revision
            || binding.generation != self.time_authority_revision()
            || pair.instance_id != expected.pre_instance_id
            || project != expected.project_hash.as_str()
            || binding.pair_owner_id != expected.owner_id
            || binding.post_instance_id != expected.post_instance_id
            || binding.claimed_at_bits != expected.claimed_at_bits
        {
            return None;
        }
        // The POST session can retire its span before the IO writer gets
        // this cache lock. The cached pair still carries the old token.
        if expected.post_span.token != self.time_post_span_token() {
            return None;
        }
        let view = delta.time.sound_window(expected, cutoff)?;
        (expected.post_span.token == self.time_post_span_token()
            && binding.generation == self.time_authority_revision())
        .then_some(view)
    }

    /// UI presentation: Err(true) only for verified temporary contention.
    pub fn paired_sound_window_presentation(
        &self,
        expected: &TimeComparisonView,
        cutoff: u64,
    ) -> Result<Option<Vec<SoundPairPoint>>, bool> {
        let delta = self.delta.try_lock().map_err(|e| match e {
            std::sync::TryLockError::WouldBlock => true,
            std::sync::TryLockError::Poisoned(_) => false,
        })?;
        Ok((|| -> Option<Vec<SoundPairPoint>> {
            let pair = delta.pair_key()?;
            let binding = pair.post_binding.as_ref()?;
            let project = pair.instance_dir.parent()?.file_name()?.to_str()?;
            if binding.generation != expected.binding_revision
                || binding.generation != self.time_authority_revision()
                || pair.instance_id != expected.pre_instance_id
                || project != expected.project_hash.as_str()
                || binding.pair_owner_id != expected.owner_id
                || binding.post_instance_id != expected.post_instance_id
                || binding.claimed_at_bits != expected.claimed_at_bits
            {
                return None;
            }
            // The POST session can retire its span before the IO writer gets
            // this cache lock. The cached pair still carries the old token.
            if expected.post_span.token != self.time_post_span_token() {
                return None;
            }
            let view = delta.time.sound_window(expected, cutoff)?;
            (expected.post_span.token == self.time_post_span_token()
                && binding.generation == self.time_authority_revision())
            .then_some(view)
        })())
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
        let post_span = self.time_post_span_token();
        let view = delta.time.view(
            pair,
            delta.time_history.as_deref(),
            resolution,
            lower,
            cutoff,
            capacity,
        );
        if binding.generation != self.time_authority_revision()
            || post_span != self.time_post_span_token()
            // A reset before this read can leave an older span cached until IO catches up.
            // The surrounding live checks alone would then agree on the new token.
            || view
                .as_ref()
                .ok()
                .and_then(Option::as_ref)
                .is_some_and(|view| view.post_span.token != 0 && view.post_span.token != post_span)
        {
            return Some(Ok(None));
        }
        Some(view)
    }

    /// Typed comparison separates the original cache lock miss from actual absent proof.
    pub fn time_comparison_presentation(
        &self,
        resolution: MeterHistoryResolution,
        lower: u64,
        cutoff: u64,
        capacity: usize,
    ) -> Result<
        Result<Option<TimeComparisonView>, crate::meter_history::TimeHistoryCountOverflow>,
        bool,
    > {
        let delta = self.delta.try_lock().map_err(|e| match e {
            std::sync::TryLockError::WouldBlock => true,
            std::sync::TryLockError::Poisoned(_) => false,
        })?;
        let Some(pair) = delta.pair_key() else {
            return Ok(Ok(None));
        };
        let Some(binding) = pair.post_binding.as_ref() else {
            return Ok(Ok(None));
        };
        if binding.generation != self.time_authority_revision() {
            return Ok(Ok(None));
        }
        let post_span = self.time_post_span_token();
        let view = delta.time.view(
            pair,
            delta.time_history.as_deref(),
            resolution,
            lower,
            cutoff,
            capacity,
        );
        if binding.generation != self.time_authority_revision()
            || post_span != self.time_post_span_token()
            // A reset before this read can leave an older span cached until IO catches up.
            // The surrounding live checks alone would then agree on the new token.
            || view
                .as_ref()
                .ok()
                .and_then(Option::as_ref)
                .is_some_and(|view| view.post_span.token != 0 && view.post_span.token != post_span)
        {
            return Ok(Ok(None));
        }
        Ok(view)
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
        assert!(matches!(
            exchange.time_comparison_presentation(MeterHistoryResolution::Hz10, 0, 0, 0),
            Err(true)
        ));
        drop(guard);
        assert!(matches!(
            exchange.time_comparison_presentation(MeterHistoryResolution::Hz10, 0, 0, 0),
            Ok(Ok(None))
        ));
        assert!(matches!(
            exchange.time_comparison(MeterHistoryResolution::Hz10, 0, 0, 0),
            Some(Ok(None))
        ));
    }
}
