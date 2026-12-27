//! Non-RT consumer of an already admitted SIGNAL capture; no audio activation.
use std::num::{NonZeroU32, NonZeroU64};
use std::sync::{
    atomic::{AtomicU64, Ordering},
    Arc,
};
use std::time::Instant;

use kirin_measure::{
    measure_completed_document::{
        completed_response_metric, CompletedLocalMeasurement, CompletedRepeat,
    },
    measure_export::{Metric, PlotEvidence, SignalKind, Source},
    measure_probe_delay::{consistent_pilot_takes, split_lag, PilotTake},
    measure_probe_gate::{
        ProbeRenderClock, ProbeRepeatMark, ProbeRunBinding, ProbeSpanExpectation,
    },
    measure_probe_response::{QualifiedSweepObservation, SweepNoiseFloor},
    measure_probe_signal::{ProbeTable, RESPONSE_FRAMES},
    measure_probe_stages::ProbeStages,
    measure_probe_write::WrittenProbeSpan,
    measure_result_owner::adapter::RunFailure,
};

use super::{
    post_capture::{
        self, FinishedPostCapture, PostCapturePoll, PostCaptureReader, PostCaptureSpec, PostIngress,
    },
    MeasureCompletion, MeasureCompletionError,
};

#[path = "measure_recipe_worker.rs"]
pub mod recipes;
#[path = "measure_signal_worker_thread.rs"]
mod service;
pub use service::{SignalWorkerHandle, SignalWrittenProof};

/// Owned by the non-RT worker until the corresponding PRE write proof arrives.
struct SignalRepeat {
    reader: PostCaptureReader,
    capture: Option<FinishedPostCapture>,
    deadline: Instant,
    mark: ProbeRepeatMark,
}

pub enum SignalWorkerTurn {
    Pending,
    PendingPreProof,
    Observed,
    Failed,
    Retired,
}

struct QualifiedSignalTake {
    pcm_from_pre_start: Vec<f32>,
    pilot: PilotTake,
    repeat: CompletedRepeat,
    floors: SweepNoiseFloor,
}

/// Exact non-RT analysis selection, independent of the host admission.
pub struct SignalAnalysisSelection {
    pub comparison_epoch: NonZeroU64,
    pub max_lag_frames: NonZeroU32,
    pub channel: usize,
    pub run_deadline: Instant,
}

pub struct SignalMeasureWorker {
    completion: Option<MeasureCompletion>,
    reference: ProbeTable,
    binding: ProbeRunBinding,
    next_repeat: Option<SignalRepeat>,
    observed: Vec<QualifiedSignalTake>,
    max_lag_frames: usize,
    analysis_channel: usize,
    run_deadline: Instant,
    channels: Option<usize>,
    prior: Option<(ProbeRenderClock, i64)>,
    expected_digest: [u8; 32],
    comparison_epoch: NonZeroU64,
}

// Fixed RESPONSE FFT axis: validate the exact bins/count before reserving
// the three recordings, so a bad plan cannot consume three valid takes.
fn permits_response_grid(rate_hz: u32, frequencies: &[f64], expected: NonZeroU32) -> bool {
    let last = RESPONSE_FRAMES / 2;
    if frequencies.is_empty() {
        return expected.get() == last + 1;
    }
    if frequencies.len() > last as usize
        || frequencies.len() != expected.get() as usize
        || rate_hz == 0
    {
        return false;
    }
    let step = f64::from(rate_hz) / f64::from(RESPONSE_FRAMES);
    let mut seen = std::collections::HashSet::with_capacity(frequencies.len());
    frequencies.iter().copied().all(|hz| {
        if !hz.is_finite() || hz <= 0.0 {
            return false;
        }
        let bin = (hz / step).round();
        bin <= f64::from(last) && (bin * step).total_cmp(&hz).is_eq() && seen.insert(bin as u32)
    })
}

fn select_requested_points(
    mut metric: Metric,
    frequencies: &[f64],
    expected_points: NonZeroU32,
) -> Option<Metric> {
    if !frequencies.is_empty() {
        let mut indices = Vec::with_capacity(frequencies.len());
        for frequency in frequencies {
            // The canonical plan can select native FFT points, not invent
            // a measurement between two observed bins.
            indices.push(
                metric
                    .curve
                    .binary_search_by(|point| point.frequency_hz.total_cmp(frequency))
                    .ok()?,
            );
        }
        indices.sort_unstable();
        indices.dedup();
        if indices.len() != frequencies.len() {
            return None;
        }
        metric.curve = indices
            .into_iter()
            .map(|index| metric.curve[index].clone())
            .collect();
    }
    (metric.curve.len() == expected_points.get() as usize
        && metric.curve.iter().any(|point| {
            point.value.is_some() || matches!(point.evidence, Some(PlotEvidence::Varying { .. }))
        }))
    .then_some(metric)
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
        selection: SignalAnalysisSelection,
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
            || !permits_response_grid(
                context.sample_rate_hz,
                &context.plan.frequencies_hz,
                completion.planned_points,
            )
            || context.sample_rate_hz != reference.rate_hz()
            || !context
                .plan
                .build_recorded_probe_reference(context.sample_rate_hz)
                .is_ok_and(|planned| planned.program_digest() == expected_digest)
            || context.plan.recorded_capture_frames()
                != u64::try_from(reference.samples().len()).ok()
            || reference.sync_frames() == 0
            || selection.channel >= 2
            || Instant::now() >= selection.run_deadline
            || selection.max_lag_frames.get() > context.sample_rate_hz.saturating_mul(2)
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
            max_lag_frames: selection.max_lag_frames.get() as usize,
            analysis_channel: selection.channel,
            run_deadline: selection.run_deadline,
            channels: None,
            prior: Some(safety_write.range()),
            expected_digest,
            comparison_epoch: selection.comparison_epoch,
        })
    }

    /// Reserve the bounded transport for an already authorized repeat without
    /// enabling native audio or changing the separate host/mute permission.
    pub fn prepare_repeat(
        &mut self,
        mark: ProbeRepeatMark,
        channels: usize,
        expected_frames: u64,
        deadline: Instant,
        callback_watermark_ns: Arc<AtomicU64>,
    ) -> Option<PostIngress> {
        let owner = self.completion.as_ref()?;
        let binding = mark.for_run(self.binding)?;
        let capture_id = mark.capture_id();
        if self.next_repeat.is_some()
            || Instant::now() >= deadline
            || deadline > self.run_deadline
            || self.observed.len() >= 3
            || self.analysis_channel >= channels
            || self.channels.is_some_and(|prior| prior != channels)
            || self
                .observed
                .iter()
                .any(|take| take.repeat.capture_id == capture_id)
        {
            return None;
        }
        let minimum = self
            .reference
            .samples()
            .len()
            .checked_add(self.max_lag_frames)?;
        if expected_frames < u64::try_from(minimum).ok()? {
            return None;
        }
        let (ingress, reader, _) = post_capture::prepare(PostCaptureSpec {
            binding,
            capture_id,
            channels,
            expected_frames,
            rate: owner.context.sample_rate_hz,
            callback_watermark_ns,
            owner_live: Arc::clone(&owner.active),
            deadline,
        })?;
        // Only install the reader constructed above with this endpoint's
        // owner lease. A matching wire binding is not another owner's lease.
        self.next_repeat = Some(SignalRepeat {
            reader,
            capture: None,
            deadline,
            mark,
        });
        Some(ingress)
    }

    pub fn poll(&mut self, proof: Option<&SignalWrittenProof>) -> SignalWorkerTurn {
        let Some(owner) = &self.completion else {
            return SignalWorkerTurn::Retired;
        };
        if !owner.active.load(Ordering::Acquire) {
            self.next_repeat = None;
            self.completion = None;
            return SignalWorkerTurn::Retired;
        }
        if Instant::now() >= self.run_deadline {
            return self.analysis_failed();
        }
        let Some(repeat) = self.next_repeat.as_mut() else {
            return SignalWorkerTurn::Pending;
        };
        // The repeat remains pending until both POST capture and the real
        // PRE proof arrive. A completed POST alone does not extend its deadline.
        if Instant::now() >= repeat.deadline {
            return self.analysis_failed();
        }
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
        let Some(proof) = proof else {
            return SignalWorkerTurn::PendingPreProof;
        };
        let Some((binding, capture)) = self.next_repeat.take().and_then(|repeat| {
            let binding = repeat.mark.for_run(self.binding)?;
            if !proof.accepted.matches(repeat.mark) {
                return None;
            }
            Some((binding, repeat.capture?))
        }) else {
            return self.analysis_failed();
        };
        let (rate, frames) = (owner.context.sample_rate_hz, self.reference.samples().len());
        let Some(observed) = self.qualify_capture(&capture, binding, proof, rate, frames) else {
            return self.analysis_failed();
        };
        if capture.samples().is_none()
            || Instant::now() >= self.run_deadline
            || !owner.active.load(Ordering::Acquire)
        {
            return self.analysis_failed();
        }
        self.prior = Some(proof.span.range());
        self.channels = Some(capture.channels());
        self.observed.push(observed);
        SignalWorkerTurn::Observed
    }

    fn qualify_capture(
        &self,
        capture: &FinishedPostCapture,
        binding: ProbeRunBinding,
        proof: &SignalWrittenProof,
        rate: u32,
        frames: usize,
    ) -> Option<QualifiedSignalTake> {
        let floors = proof.floors;
        let emitted = &proof.span;
        let observed_clock = capture.host_span()?;
        let capture_id = capture.capture_id();
        let channels = capture.channels();
        if !floors.is_usable()
            || capture.binding() != binding
            || capture.sample_rate_hz() != rate
            || !matches!(channels, 1 | 2)
            || self.analysis_channel >= channels
            || self.channels.is_some_and(|prior| prior != channels)
            || self
                .observed
                .iter()
                .any(|take| take.repeat.capture_id == capture_id)
        {
            return None;
        }
        let start = ProbeSpanExpectation {
            binding,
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
        let end = usize::try_from(observed_clock.end.checked_sub(observed_clock.start)?).ok()?;
        let mono: Vec<f32> = pcm
            .get(start.checked_mul(channels)?..end.checked_mul(channels)?)?
            .chunks_exact(channels)
            .map(|frame| frame[self.analysis_channel])
            .collect();
        let source = self.reference.samples();
        let max_lag = self.max_lag_frames;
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
        Some(QualifiedSignalTake {
            pcm_from_pre_start: mono,
            pilot,
            repeat: CompletedRepeat {
                capture_id,
                frames: u64::try_from(frames).ok()?,
            },
            floors,
        })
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
        if Instant::now() >= self.run_deadline || !owner.active.load(Ordering::Acquire) {
            owner.fail(RunFailure::SourceUnavailable);
            return Err(MeasureCompletionError::Retired);
        }
        let Ok([a, b, c]) = <[_; 3]>::try_from(std::mem::take(&mut self.observed)) else {
            owner.fail(RunFailure::AnalysisFailed);
            return Err(MeasureCompletionError::Retired);
        };
        let selected = (|| {
            let delay = consistent_pilot_takes([a.pilot, b.pilot, c.pilot]).ok()?;
            let whole = split_lag(delay).0 as usize;
            let sync = self.reference.sync_frames();
            let source = self.reference.samples().get(sync..)?;
            let analyse = |take: &QualifiedSignalTake| {
                let start = sync.checked_add(whole)?;
                let end_with_tail = sync
                    .checked_add(delay.ceil() as usize)?
                    .checked_add(source.len())?;
                if take.pcm_from_pre_start.len() < end_with_tail {
                    return None;
                }
                QualifiedSweepObservation::from_aligned_capture(
                    self.binding.ticket(),
                    take.repeat.capture_id,
                    source,
                    take.pcm_from_pre_start
                        .get(start..start.checked_add(source.len())?)?,
                    owner.context.sample_rate_hz,
                    delay,
                    take.floors,
                )
                .ok()
            };
            let (x, y, z) = (analyse(&a)?, analyse(&b)?, analyse(&c)?);
            completed_response_metric(self.binding.ticket(), [&x, &y, &z], self.comparison_epoch)
                .ok()
                .flatten()
        })();
        let Some(metric) = selected.and_then(|metric| {
            select_requested_points(
                metric,
                &owner.context.plan.frequencies_hz,
                owner.planned_points,
            )
        }) else {
            owner.fail(RunFailure::AnalysisFailed);
            return Err(MeasureCompletionError::Retired);
        };
        if Instant::now() >= self.run_deadline {
            owner.fail(RunFailure::AnalysisFailed);
            return Err(MeasureCompletionError::Retired);
        }
        document.observed_context = owner.context.clone();
        document.observed_points = u32::try_from(metric.curve.len()).unwrap_or(0);
        document.observed_repeats = vec![a.repeat, b.repeat, c.repeat];
        document.results = vec![metric];
        owner.complete(document)
    }
}
