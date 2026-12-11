//! Development-only, non-RT probe reservation inside the FFI crate.
//! No C ABI, host admission, audio callbacks, or document output.
use std::{
    num::{NonZeroU32, NonZeroU64},
    sync::{
        atomic::{AtomicBool, AtomicU64, AtomicU8, Ordering},
        Arc,
    },
    time::Instant,
};

use kirin_measure::{
    measure_export::Source,
    measure_probe_delay::{DelayError, PilotTake},
    measure_probe_gate::{ProbeGate, ProbeRenderClock, Route},
    measure_probe_post_mute::PostMute,
    measure_probe_signal::ProbeTable,
    measure_probe_stages::{ProbeStages, StageState, Trial},
    measure_probe_write::WrittenProbeSpan,
    measure_result_owner::{
        adapter::{RunFailure, RunState},
        MeasureRunContext, MeasureTicket,
    },
};

use crate::measure_display_ffi::{KirinMeasureDisplayOwner, MeasureCompletion};

#[path = "measure_probe_post_ingress.rs"]
pub mod post_ingress;
use post_ingress::{FinishedPostCapture, PostCapturePoll, PostCaptureReader};

const PILOT_PENDING: u8 = 0;
const PILOT_ADMITTED: u8 = 1;
const PILOT_REJECTED: u8 = 2;

/// The single non-RT reader owns one repeat, including a delivered capture
/// waiting for its actual PRE write proof. It never owns the audio producer.
pub struct DevPilotWorker {
    reader: PostCaptureReader,
    delivered: Option<FinishedPostCapture>,
    max_pre_roll: usize,
    max_lag: usize,
    verdict: Arc<AtomicU8>,
}

impl Drop for DevPilotWorker {
    fn drop(&mut self) {
        let _ = self.verdict.compare_exchange(
            PILOT_PENDING,
            PILOT_REJECTED,
            Ordering::AcqRel,
            Ordering::Acquire,
        );
    }
}

/// A development-worker turn. A pilot observation is delay evidence only;
/// it is neither an accepted measurement nor permission to adjust the route.
pub enum DevPilotWorkerTurn {
    Pending,
    PendingPreProof,
    Observed(PilotTake),
    Unavailable(DelayError),
    Consumed,
}

/// Hand across the future SPSC boundary as a value, never as an owner pointer.
/// Match the exact trial and result owner generation. Independently reserved
/// runs may otherwise have identical stages, route values, and level.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct ProbeRunBinding {
    trial: Trial,
    ticket: MeasureTicket,
}

impl ProbeRunBinding {
    pub fn accepts(self, ticket: MeasureTicket, trial: Trial) -> bool {
        self.ticket == ticket && self.trial == trial
    }
}

/// Holds inactive U01/U02 state and the single owner-issued endpoint. Nothing
/// borrows audio; neither gate press nor mute begin is exposed by this module.
#[must_use]
pub struct DevMeasureProbeReservation {
    binding: ProbeRunBinding,
    stages: ProbeStages,
    expected_capture_frames: u64,
    run_deadline: Instant,
    planned_repeats: u8,
    completed_repeats: u8,
    capture_channels: Option<usize>,
    active_repeat: Option<Arc<post_ingress::PostRepeatLease>>,
    pilot_turn: Option<(Instant, Arc<AtomicU8>)>,
    owner_live: Arc<AtomicBool>,
    last_capture_id: u64,
    last_observed_pre_span: Option<(ProbeRenderClock, i64)>,
    callback_watermark_ns: Arc<AtomicU64>,
    sample_rate_hz: u32,
    limit_cdbfs: i16,
    reference: ProbeTable,
    initial_pilot: Box<[f32]>,
    initial_program: [u8; 32],
    _pre_gate: ProbeGate,
    _post_mute: PostMute,
    completion: Option<MeasureCompletion>,
}

impl DevMeasureProbeReservation {
    /// Non-RT only. No route is admitted for PRE or POST output by reserving it.
    /// The existing owner validates run context and advances its own generation.
    pub fn reserve(
        owner: &mut KirinMeasureDisplayOwner,
        context: MeasureRunContext,
        route: Route,
        limit_cdbfs: i16,
        planned_points: NonZeroU32,
        run_deadline: Instant,
    ) -> Option<Self> {
        if context.source != Source::Signal
            || context.plan.calibration_id.is_some()
            || Instant::now() >= run_deadline
        {
            return None;
        }
        let stages = ProbeStages::prepare(route, limit_cdbfs)?;
        let StageState::AwaitingPress(trial) = stages.state() else {
            return None;
        };
        let expected_capture_frames = context.plan.recorded_capture_frames()?;
        let sample_rate_hz = context.sample_rate_hz;
        let planned_repeats = context.plan.repeats;
        // Do not move the owner to Pending for a signal which cannot be built
        // from its recorded plan, or raise the permitted stage level beyond it.
        let maximum_requested = context
            .plan
            .levels_dbfs
            .iter()
            .copied()
            .chain(context.plan.sync_prefix.map(|prefix| prefix.peak_dbfs))
            .reduce(f64::max)?;
        let requested_cdbfs = maximum_requested * 100.0;
        if !requested_cdbfs.is_finite() || (requested_cdbfs - f64::from(limit_cdbfs)).abs() > 1e-8 {
            return None;
        }
        let reference = context
            .plan
            .build_recorded_probe_reference(sample_rate_hz)
            .ok()?;
        // The only attached development worker needs an actual pilot.
        // A body-only plan belongs to a different, future capture runner.
        let pilot_frames = reference.sync_frames();
        if !(32..=4096).contains(&pilot_frames) {
            return None;
        }
        // Cache one exact prepared stage digest and its small pilot before
        // starting. Each real capture need not allocate or hash a full sweep.
        let initial = reference.attenuated_offline(limit_cdbfs, trial.peak_cdbfs)?;
        let initial_program = initial.program_digest();
        let initial_pilot = initial.samples().get(..pilot_frames)?.into();
        drop(initial);
        if Instant::now() >= run_deadline {
            return None;
        }
        let completion = owner.begin_local_result(context, planned_points)?;
        // The mutable owner is exclusive throughout this reservation; this is
        // the generation just issued by begin_local_result, not a UI selection.
        let RunState::Pending(ticket) = owner.display_state() else {
            let _ = completion.fail(RunFailure::SourceUnavailable);
            return None;
        };
        let owner_live = completion.active_flag();
        Some(Self {
            binding: ProbeRunBinding { trial, ticket },
            stages,
            expected_capture_frames,
            run_deadline,
            planned_repeats,
            completed_repeats: 0,
            capture_channels: None,
            active_repeat: None,
            pilot_turn: None,
            owner_live,
            last_capture_id: 0,
            last_observed_pre_span: None,
            callback_watermark_ns: Arc::new(AtomicU64::new(0)),
            sample_rate_hz,
            limit_cdbfs,
            reference,
            initial_pilot,
            initial_program,
            _pre_gate: ProbeGate::default(),
            _post_mute: PostMute::default(),
            completion: Some(completion),
        })
    }

    pub fn binding(&self) -> ProbeRunBinding {
        self.binding
    }

    pub fn stage(&self) -> StageState {
        self.stages.state()
    }

    /// Reference for the non-RT worker, always from the source plan already
    /// reserved for this exact result. This is not proof that PRE emitted it.
    /// Never use this generated table as a substitute for capture evidence.
    pub fn planned_reference(&self) -> &ProbeTable {
        &self.reference
    }

    /// Prepare the exact currently offered safety stage before handing it to
    /// PRE. The stage must be the same immutable reservation, and building
    /// its reference does not start or authorize audio.
    pub fn reference_for_stage(&self, offered: Trial) -> Option<ProbeTable> {
        if self.stages.state() != StageState::AwaitingPress(offered) {
            return None;
        }
        self.reference
            .attenuated_offline(self.limit_cdbfs, offered.peak_cdbfs)
    }

    /// Non-RT preparation for one independent, future POST repeat.
    /// This does not provide PCM admission, attachment, or a completion endpoint.
    fn prepare_post_repeat(
        &mut self,
        capture_id: NonZeroU64,
        channels: usize,
        capture_frames: u64,
        capture_deadline: Instant,
    ) -> Option<(post_ingress::PostIngress, post_ingress::PostCaptureReader)> {
        if self.service_run_deadline()
            || !self.owner_live.load(Ordering::Acquire)
            || capture_deadline > self.run_deadline
        {
            return None;
        }
        if let Some(active) = self.active_repeat.as_ref() {
            match active.progress() {
                post_ingress::RepeatProgress::Active => return None,
                post_ingress::RepeatProgress::Ended { complete } => {
                    // PCM receipt alone does not finish a pilot worker's
                    // repeat. While that worker is alive, wait only within
                    // its lease; a rejected/abandoned pilot can be retried.
                    let accepted = match self.pilot_turn.as_ref() {
                        Some((deadline, verdict)) => match verdict.load(Ordering::Acquire) {
                            PILOT_ADMITTED => complete,
                            PILOT_PENDING if complete && Instant::now() < *deadline => return None,
                            _ => false,
                        },
                        // A delivered reader lacking an attached worker
                        // verdict is not proof of a valid PRE-to-POST trial.
                        None => false,
                    };
                    self.completed_repeats += u8::from(accepted);
                    self.active_repeat = None;
                    self.pilot_turn = None;
                }
            }
        }
        // Capture IDs must come from the independent recorder, not timestamps
        // or a per-screen sequence. Permit no overlapping repeat and no reuse
        // of an observed block, even after a failed capture left partial PCM.
        if self.completed_repeats >= self.planned_repeats
            || capture_id.get() <= self.last_capture_id
            || self
                .capture_channels
                .is_some_and(|layout| layout != channels)
        {
            return None;
        }
        let (ingress, reader, lease) = post_ingress::prepare(
            self.binding,
            capture_id,
            channels,
            capture_frames,
            self.sample_rate_hz,
            Arc::clone(&self.callback_watermark_ns),
            Arc::clone(&self.owner_live),
            capture_deadline,
        )?;
        // The run's observed layout is fixed by its first admitted repeat.
        // A different mono/stereo layout needs a new owner-issued ticket.
        self.capture_channels = Some(channels);
        self.last_capture_id = capture_id.get();
        self.active_repeat = Some(lease);
        Some((ingress, reader))
    }

    /// Reserve the single development worker before returning its producer.
    pub fn prepare_initial_pilot_worker(
        &mut self,
        capture_id: NonZeroU64,
        channels: usize,
        max_pre_roll: u32,
        max_lag: u32,
        capture_deadline: Instant,
    ) -> Option<(post_ingress::PostIngress, DevPilotWorker)> {
        // These margins are local capture budgets, not part of the emitted
        // signal nor evidence that the program ran. The POST reader must
        // reserve real samples, never pad the pilot search at a boundary.
        if max_pre_roll > self.sample_rate_hz || max_lag > self.sample_rate_hz * 2 {
            return None;
        }
        let capture_frames = self
            .expected_capture_frames
            .checked_add(u64::from(max_pre_roll) + u64::from(max_lag))?;
        let (ingress, reader) =
            self.prepare_post_repeat(capture_id, channels, capture_frames, capture_deadline)?;
        let verdict = Arc::new(AtomicU8::new(PILOT_PENDING));
        self.pilot_turn = Some((capture_deadline, Arc::clone(&verdict)));
        Some((
            ingress,
            DevPilotWorker {
                reader,
                delivered: None,
                max_pre_roll: max_pre_roll as usize,
                max_lag: max_lag as usize,
                verdict,
            },
        ))
    }

    /// Keep draining the bounded POST ring while the actual PRE proof is
    /// in flight. Holding a capture here neither mints a witness nor clears
    /// the owner; a foreign reader or cancelled owner cannot observe it.
    pub fn poll_initial_pilot(
        &mut self,
        worker: &mut DevPilotWorker,
        emitted: Option<&WrittenProbeSpan>,
        channel: usize,
    ) -> DevPilotWorkerTurn {
        let Some(lease_live) = self
            .active_repeat
            .as_ref()
            .and_then(|lease| worker.reader.lease_live(lease))
        else {
            return DevPilotWorkerTurn::Unavailable(DelayError::NoProof);
        };
        if self.service_run_deadline() || !lease_live || !self.owner_live.load(Ordering::Acquire) {
            worker.delivered = None;
            let _ = worker.verdict.compare_exchange(
                PILOT_PENDING,
                PILOT_REJECTED,
                Ordering::AcqRel,
                Ordering::Acquire,
            );
            return DevPilotWorkerTurn::Unavailable(DelayError::NoProof);
        }
        if emitted.is_some_and(|proof| proof.trial() != self.binding.trial)
            || self
                .capture_channels
                .is_none_or(|channels| channel >= channels)
        {
            return DevPilotWorkerTurn::Unavailable(DelayError::NoProof);
        }
        if worker.delivered.is_none() {
            match worker.reader.poll() {
                PostCapturePoll::Pending => return DevPilotWorkerTurn::Pending,
                PostCapturePoll::Invalid => {
                    worker.verdict.store(PILOT_REJECTED, Ordering::Release);
                    return DevPilotWorkerTurn::Unavailable(DelayError::NoProof);
                }
                PostCapturePoll::Delivered => return DevPilotWorkerTurn::Consumed,
                PostCapturePoll::Ready(capture) => worker.delivered = Some(capture),
            }
        }
        let Some(emitted) = emitted else {
            return DevPilotWorkerTurn::PendingPreProof;
        };
        let Some(capture) = worker.delivered.take() else {
            return DevPilotWorkerTurn::Unavailable(DelayError::NoProof);
        };
        let observed = self.inspect_initial_pilot(
            &capture,
            emitted,
            channel,
            worker.max_pre_roll,
            worker.max_lag,
        );
        // Correlation may cross the repeat boundary even if the whole run
        // still has time. Do not count a proof completed after this lease.
        if self.service_run_deadline()
            || self
                .active_repeat
                .as_ref()
                .and_then(|lease| worker.reader.lease_live(lease))
                != Some(true)
        {
            worker.verdict.store(PILOT_REJECTED, Ordering::Release);
            return DevPilotWorkerTurn::Unavailable(DelayError::NoProof);
        }
        match observed {
            Ok(take) => {
                self.last_observed_pre_span = Some(emitted.range());
                worker.verdict.store(PILOT_ADMITTED, Ordering::Release);
                DevPilotWorkerTurn::Observed(take)
            }
            Err(reason) => {
                worker.verdict.store(PILOT_REJECTED, Ordering::Release);
                DevPilotWorkerTurn::Unavailable(reason)
            }
        }
    }

    /// Non-RT worker: inspect one actual initial safety pilot, independently
    /// of whether the measured POST output itself was muted.
    /// Does not certify absence of leakage or authorize the next stage.
    fn inspect_initial_pilot(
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

    /// Service even when no POST reader can start. Expiry retires the exact
    /// reservation once and never reports a completed measurement.
    pub fn service_run_deadline(&mut self) -> bool {
        if Instant::now() < self.run_deadline {
            return false;
        }
        self.owner_live.store(false, Ordering::Release);
        if let Some(endpoint) = self.completion.take() {
            let _ = endpoint.fail(RunFailure::SourceUnavailable);
        }
        true
    }

    /// Consume the lease without allowing the caller to fabricate a completion.
    pub fn reject(mut self, reason: RunFailure) -> bool {
        self.completion
            .take()
            .is_some_and(|endpoint| endpoint.fail(reason))
    }
}

impl Drop for DevMeasureProbeReservation {
    fn drop(&mut self) {
        self.owner_live.store(false, Ordering::Release);
        if let Some(endpoint) = self.completion.take() {
            let _ = endpoint.fail(RunFailure::SourceUnavailable);
        }
    }
}
