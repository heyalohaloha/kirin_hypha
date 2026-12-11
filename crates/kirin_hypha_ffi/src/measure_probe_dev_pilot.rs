//! Validate an actual PRE pilot against the independently recorded POST span.
use super::*;

impl DevMeasureProbeReservation {
    /// Non-RT worker: inspect one actual initial safety pilot, independently
    /// of whether the measured POST output itself was muted.
    /// Does not certify absence of leakage or authorize the next stage.
    pub(super) fn inspect_initial_pilot(
        &self,
        captured: &post_ingress::FinishedPostCapture,
        emitted: &WrittenProbeSpan,
        channel: usize,
        max_pre_roll: usize,
        max_lag: usize,
    ) -> Result<PilotTake, DelayError> {
        let trial = emitted.trial();
        if !captured
            .binding()
            .accepts(self.binding.ticket, self.binding.trial)
            || trial != self.binding.trial
            || channel >= captured.channels()
            || captured.sample_rate_hz() != self.sample_rate_hz
            || max_lag > self.sample_rate_hz as usize * 2
            || !self.owner_live.load(Ordering::Acquire)
        {
            return Err(DelayError::NoProof);
        }
        let post_host = captured.host_span().ok_or(DelayError::NoProof)?;
        let (pre_start, pre_end) = emitted.range();
        // Different POST capture IDs are not independent PRE writes. Neither
        // a duplicate span nor a transport seek may become a second repeat.
        if self.last_observed_pre_span.is_some_and(|(prior, end)| {
            pre_start.source != prior.source
                || pre_start.clock_id != prior.clock_id
                || pre_start.epoch != prior.epoch
                || pre_start.position < end
        }) {
            return Err(DelayError::NoProof);
        }
        if post_host.source != pre_start.source
            || post_host.clock_id != pre_start.clock_id
            || post_host.epoch != pre_start.epoch
        {
            return Err(DelayError::NoProof);
        }
        if pre_end.checked_sub(pre_start.position) != Some(self.reference.samples().len() as i64)
            || !emitted.matches_program_digest(self.initial_program)
        {
            return Err(DelayError::NoProof);
        }
        let pilot = &self.initial_pilot;
        // Align the search to where the PRE actually emitted, with a
        // bounded lag budget. Never construct missing samples at an edge.
        let offset = pre_start
            .position
            .checked_sub(post_host.start)
            .and_then(|n| usize::try_from(n).ok())
            .ok_or(DelayError::NoProof)?;
        if offset > max_pre_roll {
            return Err(DelayError::NoProof);
        }
        let requested = pilot
            .len()
            .checked_add(max_lag)
            .ok_or(DelayError::Invalid)?;
        let channels = captured.channels();
        let pcm = captured.samples().ok_or(DelayError::NoProof)?;
        let end = offset.checked_add(requested).ok_or(DelayError::Invalid)?;
        let selected = pcm
            .get(
                offset.checked_mul(channels).ok_or(DelayError::Invalid)?
                    ..end.checked_mul(channels).ok_or(DelayError::Invalid)?,
            )
            .ok_or(DelayError::NoProof)?;
        let mono: Vec<_> = selected
            .chunks_exact(channels)
            .map(|frame| frame[channel])
            .collect();
        let take = PilotTake::from_capture(
            trial.route,
            captured.capture_id().get(),
            self.sample_rate_hz,
            pilot,
            &mono,
            max_lag,
        )?;
        self.owner_live
            .load(Ordering::Acquire)
            .then_some(take)
            .ok_or(DelayError::NoProof)
    }
}
