//! Validate an actual PRE pilot against the independently recorded POST span.
use super::*;
use kirin_measure::measure_probe_gate::ProbeSpanExpectation;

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
        if captured.binding() != self.binding
            || channel >= captured.channels()
            || captured.sample_rate_hz() != self.sample_rate_hz
            || max_lag > self.sample_rate_hz as usize * 2
            || !self.owner_live.load(Ordering::Acquire)
        {
            return Err(DelayError::NoProof);
        }
        let post_host = captured.host_span().ok_or(DelayError::NoProof)?;
        let offset = ProbeSpanExpectation {
            binding: self.binding,
            prior: self.last_observed_pre_span,
            frame_count: self.reference.samples().len(),
            program_digest: self.initial_program,
        }
        .pre_offset(
            emitted,
            ProbeRenderClock {
                source: post_host.source,
                clock_id: post_host.clock_id,
                epoch: post_host.epoch,
                position: post_host.start,
            },
        )
        .ok_or(DelayError::NoProof)?;
        let pilot = &self.initial_pilot;
        // Align the search to where the PRE actually emitted. Never pad missing samples.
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
