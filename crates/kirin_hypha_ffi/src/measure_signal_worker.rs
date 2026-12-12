//! Non-RT consumer of an already admitted SIGNAL capture; no audio activation.
use std::num::NonZeroU64;
use std::sync::atomic::Ordering;

use kirin_measure::{
    measure_completed_document::{
        completed_response_metric, CompletedLocalMeasurement, CompletedRepeat,
    },
    measure_export::{SignalKind, Source},
    measure_probe_delay::{consistent_pilot_takes, PilotTake},
    measure_probe_gate::{ProbeRenderClock, ProbeRunBinding, ProbeSpanExpectation},
    measure_probe_response::{PhaseBasis, QualifiedSweepObservation, SweepNoiseFloor},
    measure_probe_signal::ProbeTable,
    measure_probe_stages::ProbeStages,
    measure_probe_write::WrittenProbeSpan,
    measure_result_owner::adapter::RunFailure,
};

use super::{
    post_capture::{FinishedPostCapture, PostCapturePoll, PostCaptureReader},
    MeasureCompletion, MeasureCompletionError,
};

/// Owned by the non-RT worker until the corresponding PRE write proof arrives.
pub struct SignalRepeat {
    reader: PostCaptureReader,
    capture: Option<FinishedPostCapture>,
    binding: ProbeRunBinding,
}
impl SignalRepeat {
    pub fn new(reader: PostCaptureReader, binding: ProbeRunBinding) -> Self {
        Self {
            reader,
            capture: None,
            binding,
        }
    }
}

pub enum SignalWorkerTurn {
    Pending,
    PendingPreProof,
    Observed,
    Failed,
    Retired,
}

pub struct SignalMeasureWorker {
    completion: Option<MeasureCompletion>,
    reference: ProbeTable,
    binding: ProbeRunBinding,
    next_repeat: Option<SignalRepeat>,
    observed: Vec<(QualifiedSweepObservation, PilotTake, CompletedRepeat)>,
    prior: Option<(ProbeRenderClock, i64)>,
    expected_digest: [u8; 32],
    comparison_epoch: NonZeroU64,
}

impl Drop for SignalMeasureWorker {
    fn drop(&mut self) {
        if let Some(owner) = self.completion.take() {
            if owner.active.load(Ordering::Acquire) {
                owner.fail(RunFailure::SourceUnavailable);
            }
        }
    }
}

impl SignalMeasureWorker {
    /// An initial safety pilot is not a repeat. A separate, completed stage
    /// policy plus the owner-issued completion are prerequisites for this worker.
    pub fn new(
        completion: MeasureCompletion,
        stages: &ProbeStages,
        safety_write: &WrittenProbeSpan,
        reference: ProbeTable,
        binding: ProbeRunBinding,
        comparison_epoch: NonZeroU64,
    ) -> Result<Self, RunFailure> {
        let context = &completion.context;
        let expected_digest = reference.program_digest();
        if stages.completed_trial() != Some(safety_write.trial())
            || safety_write.trial() != binding.trial()
            || !safety_write.matches_program_digest(expected_digest)
            || binding.ticket() != completion.ticket
            || context.source != Source::Signal
            || context.plan.signal != Some(SignalKind::Sweep)
            || context.plan.repeats != 3
            || context.sample_rate_hz != reference.rate_hz()
            || context
                .plan
                .build_recorded_probe_reference(context.sample_rate_hz)
                .map_or(true, |planned| planned.program_digest() != expected_digest)
            || context.plan.recorded_capture_frames()
                != u64::try_from(reference.samples().len()).ok()
            || reference.sync_frames() == 0
            || !completion.active.load(Ordering::Acquire)
        {
            completion.fail(RunFailure::SourceUnavailable);
            return Err(RunFailure::SourceUnavailable);
        }
        Ok(Self {
            completion: Some(completion),
            reference,
            binding,
            next_repeat: None,
            observed: Vec::with_capacity(3),
            prior: Some(safety_write.range()),
            expected_digest,
            comparison_epoch,
        })
    }

    pub fn install_repeat(&mut self, repeat: SignalRepeat) -> bool {
        if self.completion.is_none()
            || self.next_repeat.is_some()
            || self.observed.len() >= 3
            || repeat.binding != self.binding
        {
            return false;
        }
        self.next_repeat = Some(repeat);
        true
    }

    pub fn poll(
        &mut self,
        emitted: Option<&WrittenProbeSpan>,
        floors: SweepNoiseFloor,
    ) -> SignalWorkerTurn {
        let Some(owner) = &self.completion else {
            return SignalWorkerTurn::Retired;
        };
        if !owner.active.load(Ordering::Acquire) {
            self.next_repeat = None;
            self.completion = None;
            return SignalWorkerTurn::Retired;
        }
        let Some(repeat) = self.next_repeat.as_mut() else {
            return SignalWorkerTurn::Pending;
        };
        if repeat.capture.is_none() {
            match repeat.reader.poll() {
                PostCapturePoll::Pending => return SignalWorkerTurn::Pending,
                PostCapturePoll::Ready(capture) => repeat.capture = Some(capture),
                PostCapturePoll::Invalid | PostCapturePoll::Delivered => {
                    return self.analysis_failed()
                }
            }
        }
        if repeat
            .capture
            .as_ref()
            .is_some_and(|capture| capture.host_span().is_none())
        {
            return self.analysis_failed();
        }
        let Some(emitted) = emitted else {
            return SignalWorkerTurn::PendingPreProof;
        };
        let Some(capture) = self.next_repeat.take().and_then(|repeat| repeat.capture) else {
            return self.analysis_failed();
        };
        let (rate, frames) = (owner.context.sample_rate_hz, self.reference.samples().len());
        let Some(observed) = self.qualify_capture(&capture, emitted, floors, rate, frames) else {
            return self.analysis_failed();
        };
        if capture.samples().is_none() || !owner.active.load(Ordering::Acquire) {
            return self.analysis_failed();
        }
        self.prior = Some(emitted.range());
        self.observed.push(observed);
        SignalWorkerTurn::Observed
    }

    fn qualify_capture(
        &self,
        capture: &FinishedPostCapture,
        emitted: &WrittenProbeSpan,
        floors: SweepNoiseFloor,
        rate: u32,
        frames: usize,
    ) -> Option<(QualifiedSweepObservation, PilotTake, CompletedRepeat)> {
        let observed_clock = capture.host_span()?;
        let capture_id = capture.capture_id();
        let channels = capture.channels();
        if capture.binding() != self.binding
            || capture.sample_rate_hz() != rate
            || !matches!(channels, 1 | 2)
            || self
                .observed
                .iter()
                .any(|(_, _, repeat)| repeat.capture_id == capture_id)
        {
            return None;
        }
        let start = ProbeSpanExpectation {
            binding: self.binding,
            prior: self.prior,
            frame_count: frames,
            program_digest: self.expected_digest,
        }
        .pre_offset(
            emitted,
            ProbeRenderClock {
                source: observed_clock.source,
                clock_id: observed_clock.clock_id,
                epoch: observed_clock.epoch,
                position: observed_clock.start,
            },
        )?;
        let sync = self.reference.sync_frames();
        let pcm = capture.samples()?;
        let mono: Vec<f32> = pcm
            .get(start.checked_mul(channels)?..start.checked_add(frames)?.checked_mul(channels)?)?
            .chunks_exact(channels)
            .map(|frame| frame[0])
            .collect();
        let source = self.reference.samples();
        // Search only within captured PCM. Sweep shape remains on the observed raw grid.
        let max_lag = usize::try_from(rate / 100)
            .ok()?
            .min(frames.checked_sub(sync)?);
        let pilot = PilotTake::from_capture(
            self.binding.trial().route,
            capture_id.get(),
            rate,
            source.get(..sync)?,
            mono.get(..sync.checked_add(max_lag)?)?,
            max_lag,
        )
        .ok()?;
        // A late response needs actually observed trailing samples. A window
        // clipped to the PRE write extent is not a failed/missing tail we can pad.
        let lag = pilot.lag_samples();
        let tail = observed_clock.end.checked_sub(emitted.range().1)?;
        if !lag.is_finite() || lag < 0.0 || (tail as f64) < lag.ceil() {
            return None;
        }
        let response = QualifiedSweepObservation::from_capture(
            self.binding.ticket(),
            capture_id,
            source.get(sync..)?,
            mono.get(sync..)?,
            rate,
            PhaseBasis::Raw,
            floors,
        )
        .ok()?;
        Some((
            response,
            pilot,
            CompletedRepeat {
                capture_id,
                frames: u64::try_from(frames).ok()?,
            },
        ))
    }

    fn analysis_failed(&mut self) -> SignalWorkerTurn {
        self.next_repeat = None;
        if let Some(owner) = self.completion.take() {
            owner.fail(RunFailure::AnalysisFailed);
        }
        SignalWorkerTurn::Failed
    }

    /// Metadata is supplied by the actual worker. Capture identity, counts and
    /// metrics are replaced by facts from this one owner's three sealed repeats.
    pub fn finish(
        mut self,
        mut document: CompletedLocalMeasurement,
    ) -> Result<(), MeasureCompletionError> {
        let Some(owner) = self.completion.take() else {
            return Err(MeasureCompletionError::Retired);
        };
        let Ok([a, b, c]) = <[_; 3]>::try_from(std::mem::take(&mut self.observed)) else {
            owner.fail(RunFailure::AnalysisFailed);
            return Err(MeasureCompletionError::Retired);
        };
        let selected = consistent_pilot_takes([a.1, b.1, c.1]).ok().and_then(|_| {
            completed_response_metric(
                self.binding.ticket(),
                [&a.0, &b.0, &c.0],
                self.comparison_epoch,
            )
            .ok()
            .flatten()
        });
        let Some(metric) = selected else {
            owner.fail(RunFailure::AnalysisFailed);
            return Err(MeasureCompletionError::Retired);
        };
        document.observed_context = owner.context.clone();
        document.observed_points = u32::try_from(metric.curve.len()).unwrap_or(0);
        document.observed_repeats = vec![a.2, b.2, c.2];
        document.results = vec![metric];
        owner.complete(document)
    }
}
