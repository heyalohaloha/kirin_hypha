//! Non-RT qualification for all SIGNAL recipes. A take consumes real PRE
//! write/acceptance evidence and sealed POST data, never UI values or labels.
use super::{
    FinishedPostCapture, NonZeroU64, PilotTake, ProbeRenderClock, ProbeRepeatMark, ProbeRunBinding,
    ProbeSpanExpectation, ProbeTable, RunFailure, SignalWrittenProof,
};
use kirin_measure::{
    measure_probe_gate::{AcceptedProbeRepeat, Route},
    measure_probe_stages::ProbeStages,
    measure_probe_write::WrittenProbeSpan,
    measure_result_owner::MeasureTicket,
};
use std::ops::Range;
#[path = "measure_metric_dispatch.rs"]
mod dispatch;
pub use dispatch::{ControlEvidence, MetricPlan, Reading, TimingWindow};

/// A receipt must not require manufacturing a sweep noise floor for a
/// non-sweep measurement. The sweep-specific worker retains its own checks.
pub struct NativeReceipt {
    pub span: WrittenProbeSpan,
    pub accepted: AcceptedProbeRepeat,
}
impl From<SignalWrittenProof> for NativeReceipt {
    fn from(receipt: SignalWrittenProof) -> Self {
        Self {
            span: receipt.span,
            accepted: receipt.accepted,
        }
    }
}

#[derive(Clone, Copy, Debug)]
pub struct CaptureTrace {
    pub id: NonZeroU64,
    pub digest: [u8; 32],
    pub first: ProbeRenderClock,
    pub end: i64,
    // Whole PRE span includes the synchronisation chirp. The paired body
    // interval is separate, ready for the AUTO ledger without re-slicing.
    pub body_first: i64,
    pub body_frames: NonZeroU64,
    pub lag_samples: f64,
    pub gain_db: Option<f64>,
}

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Treatment {
    Main,
    LowerCarrier,
    UpperCarrier,
    Direct,
    Oversampled,
    Left,
    Right,
    Mid,
    Side,
    QuietHistory,
    LoudHistory,
    Floor,
}

/// Ordered operations captured before emission. Different controls may have
/// different programs but may never be filled from one repeated receipt.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct PlannedTake {
    pub treatment: Treatment,
    pub digest: [u8; 32],
    pub interval: Range<usize>, // absolute in the source including sync prefix
    pub channel: usize,
}

pub struct AnalysisRecipe<'a> {
    pub recipe_id: NonZeroU64,
    pub safety: ProbeRunBinding,
    pub sample_rate_hz: u32,
    pub schedule: &'a [PlannedTake],
    pub metric: MetricPlan<'a>,
}

pub struct VerifiedTake {
    safety: ProbeRunBinding,
    plan: PlannedTake,
    sealed: FinishedPostCapture,
    pre: Vec<f32>,
    right: Vec<f32>,
    post: Vec<f32>,
    stereo_post: Vec<f32>,
    first: ProbeRenderClock,
    end: i64,
    pilot: PilotTake,
}
impl VerifiedTake {
    #[allow(clippy::too_many_arguments)] // Independent proofs the seal cross-checks.
    pub fn seal(
        recipe: &AnalysisRecipe<'_>,
        index: usize,
        stages: &ProbeStages,
        mark: ProbeRepeatMark,
        proof: NativeReceipt,
        capture: FinishedPostCapture,
        table: &ProbeTable,
        max_delay: usize,
    ) -> Option<Self> {
        let plan = recipe.schedule.get(index)?;
        let binding = mark.for_run(recipe.safety)?;
        let channels = capture.channels();
        let rate = recipe.sample_rate_hz;
        let source = table.samples();
        let right = table.right_samples();
        let sync = table.sync_frames();
        if stages.completed_trial() != Some(recipe.safety.trial())
            || capture.binding() != binding
            || !proof.accepted.matches(mark)
            || capture.capture_id() != mark.capture_id()
            || capture.sample_rate_hz() != rate
            || table.rate_hz() != rate
            || table.program_digest() != plan.digest
            || !(1..=2).contains(&channels)
            || plan.channel >= channels
            || right.is_some_and(|r| channels != 2 || r.len() != source.len())
            || plan.interval.is_empty()
            || if matches!(recipe.metric, MetricPlan::Sync) {
                sync != 4096 || source.len() != sync || plan.interval != (0..sync)
            } else {
                plan.interval.start < sync
            }
            || plan.interval.end > source.len()
            || !(32..=4096).contains(&sync)
            || max_delay == 0
            || max_delay > rate as usize * 2
        {
            return None;
        }
        let host = capture.host_span()?;
        let (first, end) = proof.span.range();
        let offset = ProbeSpanExpectation {
            binding,
            prior: None,
            frame_count: source.len(),
            program_digest: plan.digest,
        }
        .pre_offset(
            &proof.span,
            ProbeRenderClock {
                source: host.source,
                clock_id: host.clock_id,
                epoch: host.epoch,
                position: host.start,
            },
        )?;
        let pcm = capture.samples()?;
        let selected = if plan.channel == 1 {
            right.unwrap_or(source)
        } else {
            source
        };
        let pilot_post = pcm
            .get(offset.checked_mul(channels)?..)?
            .chunks_exact(channels)
            .take(sync + max_delay)
            .map(|block| block[plan.channel])
            .collect::<Vec<_>>();
        let pilot = PilotTake::from_capture(
            recipe.safety.trial().route,
            mark.capture_id().get(),
            rate,
            selected.get(..sync)?,
            &pilot_post,
            max_delay,
        )
        .ok()?;
        let lag = pilot.lag_samples();
        if !lag.is_finite()
            || lag < 0.
            || lag.ceil() >= max_delay as f64
            || (host.end.checked_sub(end)? as f64) < lag.ceil()
        {
            return None;
        }
        let aligned = offset.checked_add(lag.floor() as usize)?;
        let from = aligned
            .checked_add(plan.interval.start)?
            .checked_mul(channels)?;
        let to = aligned
            .checked_add(plan.interval.end)?
            .checked_mul(channels)?;
        let stereo_post = pcm.get(from..to)?.to_vec();
        let post = stereo_post
            .chunks_exact(channels)
            .map(|f| f[plan.channel])
            .collect();
        let pre = source.get(plan.interval.clone())?.to_vec();
        let right = right.unwrap_or(source).get(plan.interval.clone())?.to_vec();
        if !pre
            .iter()
            .chain(&right)
            .chain(&stereo_post)
            .all(|x| x.is_finite())
        {
            return None;
        }
        Some(Self {
            safety: recipe.safety,
            plan: plan.clone(),
            sealed: capture,
            pre,
            right,
            post,
            stereo_post,
            first,
            end,
            pilot,
        })
    }

    fn trace(&self, metric: MetricPlan<'_>) -> Option<CaptureTrace> {
        let body_first = self
            .first
            .position
            .checked_add(i64::try_from(self.plan.interval.start).ok()?)?;
        let body_frames = NonZeroU64::new(self.plan.interval.len() as u64)?;
        if body_first.checked_add(i64::try_from(body_frames.get()).ok()?)? > self.end {
            return None;
        }
        Some(CaptureTrace {
            id: self.id(),
            digest: self.plan.digest,
            first: self.first,
            end: self.end,
            body_first,
            body_frames,
            lag_samples: self.pilot.lag_samples(),
            gain_db: dispatch::metric_gain(self, metric),
        })
    }
    fn source(&self) -> &[f32] {
        if self.plan.channel == 1 {
            &self.right
        } else {
            &self.pre
        }
    }
    fn id(&self) -> NonZeroU64 {
        self.sealed.capture_id()
    }
    pub(crate) fn live(&self) -> bool {
        self.sealed.samples().is_some()
    }
}

pub struct ObservedMetrics {
    pub ticket: MeasureTicket,
    pub route: Route,
    pub recipe_id: NonZeroU64,
    pub receipts: Box<[CaptureTrace]>,
    pub reading: Reading,
    /// Admission used an upper limit; this is not measured noise power.
    pub limited_floor: bool,
}

/// Consume the takes. No second metric can be attributed to the same receipt
/// by retrying after failure. No calibration, delay or CPU value is defaulted.
pub fn analyse_recipe(
    recipe: &AnalysisRecipe<'_>,
    takes: Vec<VerifiedTake>,
    controls: &ControlEvidence<'_>,
) -> Result<ObservedMetrics, RunFailure> {
    let invalid = RunFailure::SourceUnavailable;
    if takes.is_empty() || takes.len() != recipe.schedule.len() || takes.len() > 32 {
        return Err(invalid);
    }
    let first = &takes[0];
    for (index, t) in takes.iter().enumerate() {
        if t.safety != recipe.safety
            || t.plan != recipe.schedule[index]
            || !t.live()
            || t.first.source != first.first.source
            || t.first.clock_id != first.first.clock_id
            || t.first.epoch != first.first.epoch
            || t.sealed.channels() != first.sealed.channels()
            || t.sealed.sample_rate_hz() != recipe.sample_rate_hz
            || t.plan.channel != first.plan.channel
            || takes[..index]
                .iter()
                .any(|other| other.id() == t.id() || t.first.position < other.end)
        {
            return Err(invalid);
        }
    }
    let reading = dispatch::analyse(recipe, &takes, controls).ok_or(RunFailure::AnalysisFailed)?;
    if !takes.iter().all(VerifiedTake::live) {
        return Err(invalid);
    }
    Ok(ObservedMetrics {
        ticket: recipe.safety.ticket(),
        route: recipe.safety.trial().route,
        recipe_id: recipe.recipe_id,
        receipts: takes
            .iter()
            .map(|x| x.trace(recipe.metric))
            .collect::<Option<Box<[_]>>>()
            .ok_or(RunFailure::AnalysisFailed)?,
        reading,
        limited_floor: controls
            .floor
            .is_some_and(|f| f.is_usable() && f.has_limit()),
    })
}
