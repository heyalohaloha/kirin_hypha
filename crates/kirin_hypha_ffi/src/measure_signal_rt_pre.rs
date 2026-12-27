//! A prepared SIGNAL PRE callback command. No I/O or allocation in the callback.
use super::SignalAudioPort;
use kirin_measure::{
    measure_probe_gate::{
        qualification::{ApprovedProbeRoute, ProbeCallbackFormat},
        BlockEvidence, ProbeGate, ProbeMuteRelay, ProbeOutputSample, ProbeRenderClock,
        ProbeRunBinding, Withhold,
    },
    measure_probe_signal::ProbeTable,
    measure_probe_stages::{ProbeStages, StageState, VerdictEvidence},
    measure_probe_write::{PreparedProbeWrite, WriteResult, WrittenProbeSpan},
};
use std::sync::{
    atomic::{AtomicBool, AtomicU64, Ordering},
    Arc,
};

#[path = "measure_product_noise.rs"]
pub(crate) mod noise;
struct StartSignals {
    independent_floor: AtomicBool,
    ready: AtomicBool,
    authorized: AtomicU64,
    press: AtomicU64,
}

pub struct SignalPreStartControl {
    binding: ProbeRunBinding,
    signals: Arc<StartSignals>,
}

/// One UI press names both sides. This is not evidence that POST did mute.
pub struct SignalExplicitPress {
    binding: ProbeRunBinding,
    sequence: u64,
}

impl SignalExplicitPress {
    pub(crate) fn sequence_for(&self, binding: ProbeRunBinding) -> Option<u64> {
        (self.binding == binding).then_some(self.sequence)
    }
}

impl SignalPreStartControl {
    pub(crate) fn request_floor_before_publication(&self) {
        self.signals
            .independent_floor
            .store(true, Ordering::Release);
    }
    pub fn ready_to_press(&self) -> bool {
        self.signals.ready.load(Ordering::Acquire)
    }

    /// Call only for the actual user action once PRE has observed quiet.
    /// An issued action cannot mint a second press for the same command.
    pub fn authorize_user_press(&self, explicit_press: u64) -> Option<SignalExplicitPress> {
        if explicit_press == 0
            || explicit_press == u64::MAX
            || !self.ready_to_press()
            || self
                .signals
                .authorized
                .compare_exchange(0, explicit_press, Ordering::AcqRel, Ordering::Acquire)
                .is_err()
        {
            return None;
        }
        Some(SignalExplicitPress {
            binding: self.binding,
            sequence: explicit_press,
        })
    }

    /// Once the same POST has actually cleared output, deliver that one
    /// press to PRE. The Audio Thread rechecks the real mute receipt.
    pub fn request_start(&self, press: &SignalExplicitPress) -> bool {
        let Some(sequence) = press.sequence_for(self.binding) else {
            return false;
        };
        self.ready_to_press()
            && self.signals.authorized.load(Ordering::Acquire) == sequence
            && self
                .signals
                .press
                .compare_exchange(0, sequence, Ordering::AcqRel, Ordering::Acquire)
                .is_ok()
    }
}

/// The non-RT owner issues the explicit press and an existing exact-route
/// admission before submitting this immutable waveform/one-trial command.
pub struct PreparedSignalPre {
    admission: Arc<ApprovedProbeRoute>,
    binding: ProbeRunBinding,
    mute_relay: Arc<ProbeMuteRelay>,
    stopped: Option<bool>,
    attempted_output: bool,
    last_render_end: Option<ProbeRenderClock>,
    signals: Arc<StartSignals>,
    armed: bool,
    quiet: noise::QuietInput,
    gate: ProbeGate,
    stages: ProbeStages,
    writer: PreparedProbeWrite<'static>,
}

/// Created only when the callback actually removed this exact PRE command.
/// It authorizes only safe tail handling, not publication or unmute.
pub struct SignalPreStopped {
    binding: ProbeRunBinding,
    waveform_completed: bool,
    attempted_output: bool,
    last_render_end: Option<ProbeRenderClock>,
}

impl SignalPreStopped {
    pub(crate) fn output_evidence(
        &self,
        binding: ProbeRunBinding,
    ) -> Option<(bool, bool, Option<ProbeRenderClock>)> {
        (self.binding == binding).then_some((
            self.waveform_completed,
            self.attempted_output,
            self.last_render_end,
        ))
    }
}

impl PreparedSignalPre {
    pub fn prepare(
        admission: Arc<ApprovedProbeRoute>,
        observed: ProbeCallbackFormat,
        stages: ProbeStages,
        binding: ProbeRunBinding,
        mute_relay: Arc<ProbeMuteRelay>,
        table: Arc<ProbeTable>,
    ) -> Option<(Self, SignalPreStartControl)> {
        let StageState::AwaitingPress(trial) = stages.state() else {
            return None;
        };
        if trial != binding.trial()
            || !mute_relay.matches(binding, observed.format.rate_hz)
            || !admission.admits_pre(trial.route, observed)
        {
            return None;
        }
        let writer = PreparedProbeWrite::prepare_owned(trial, table)?;
        let signals = Arc::new(StartSignals {
            independent_floor: AtomicBool::new(false),
            ready: AtomicBool::new(false),
            authorized: AtomicU64::new(0),
            press: AtomicU64::new(0),
        });
        let control = SignalPreStartControl {
            binding,
            signals: Arc::clone(&signals),
        };
        Some((
            Self {
                admission,
                binding,
                mute_relay,
                stopped: None,
                attempted_output: false,
                last_render_end: None,
                signals,
                armed: false,
                quiet: noise::QuietInput::prepared(observed.format.rate_hz),
                gate: ProbeGate::default(),
                stages,
                writer,
            },
            control,
        ))
    }

    /// The returned command may yield its actual written span off RT.
    pub(crate) fn paired_reference(
        &self,
        written: &WrittenProbeSpan,
        post: &super::post::PreparedSignalPost,
        rate: u32,
        start: i64,
    ) -> Option<[kirin_measure::measure_probe_response::QuietFloor; 2]> {
        if !self.signals.independent_floor.load(Ordering::Acquire)
            || self.binding.trial() != written.trial()
        {
            return None;
        }
        self.quiet.pair(
            post.floor_for(self.binding)?,
            written.range().0,
            start,
            rate,
        )
    }

    pub fn take_written_span(&mut self) -> Option<WrittenProbeSpan> {
        self.writer.take_written_span(&self.stages)
    }

    pub fn take_stop_receipt(&mut self) -> Option<SignalPreStopped> {
        Some(SignalPreStopped {
            binding: self.binding,
            waveform_completed: self.stopped.take()?,
            attempted_output: self.attempted_output,
            last_render_end: self.last_render_end,
        })
    }

    /// Consume the returned writer, never an active audio callback, with the
    /// separately gathered safety verdict.
    pub(super) fn conclude_product(
        mut self,
        evidence: VerdictEvidence,
        observation: kirin_measure::measure_probe_stages::WitnessObservation,
        action: u64,
    ) -> Option<ProbeStages> {
        self.writer
            .conclude_product_trial(
                &mut self.stages,
                &mut self.gate,
                evidence,
                observation,
                action,
            )
            .then_some(self.stages)
    }

    pub fn conclude(mut self, evidence: VerdictEvidence) -> Option<ProbeStages> {
        self.writer
            .conclude_observed_trial(&mut self.stages, &mut self.gate, evidence)
            .then_some(self.stages)
    }
}

pub(super) fn invalidate_pre_block(port: &mut SignalAudioPort<PreparedSignalPre>) {
    if let Some((command, _)) = port.current_for_post_drain() {
        if let StageState::Checking(trial) = command.stages.state() {
            command.stages.interrupt(trial);
            command.gate.stop();
        }
        command.signals.ready.store(false, Ordering::Release);
        command.stopped = Some(false);
        port.finish_block();
    }
}

/// Called with the prepared native callback facts. An output takeover or
/// lost physical clock is not equivalent to the last accepted observation.
pub fn apply_pre_block<Sample: ProbeOutputSample + Into<f64>>(
    port: &mut SignalAudioPort<PreparedSignalPre>,
    observed: ProbeCallbackFormat,
    mut facts: BlockEvidence,
    render_clock: Option<ProbeRenderClock>,
    output_reserved_elsewhere: bool,
    output: &mut [&mut [Sample]],
) -> WriteResult {
    let Some((command, live)) = port.current_for_post_drain() else {
        return WriteResult::PassThrough(Withhold::NotRequested);
    };
    if !live || output_reserved_elsewhere {
        if let StageState::Checking(trial) = command.stages.state() {
            command.stages.interrupt(trial);
            command.gate.stop();
        }
        command.signals.ready.store(false, Ordering::Release);
        command.stopped = Some(false);
        port.finish_block();
        return WriteResult::PassThrough(Withhold::RouteChanged);
    }
    if !command.armed {
        let press = command.signals.press.load(Ordering::Acquire);
        if press == 0 {
            let ready =
                command
                    .gate
                    .observe_qualified_before_press(facts, &command.admission, observed);
            if command.signals.independent_floor.load(Ordering::Acquire) {
                command.quiet.observe_pre(
                    output.first().map(|x| &x[..]),
                    output.get(1).map(|x| &x[..]),
                    facts,
                    render_clock,
                    command.binding.trial().route,
                );
            }
            command.signals.ready.store(ready, Ordering::Release);
            return WriteResult::PassThrough(Withhold::NotRequested);
        }
        // An occupied press slot becomes permanently consumed, including
        // while the callback is committing it and before the UI observes ready=false.
        command.signals.press.store(u64::MAX, Ordering::Release);
        let ready = command.signals.ready.swap(false, Ordering::AcqRel);
        let trial = command.binding.trial();
        if !ready
            || !command.stages.begin_prepared_command(press, trial)
            || !command.gate.press(press, trial.route)
        {
            command.stopped = Some(false);
            port.finish_block();
            return WriteResult::PassThrough(Withhold::StateUnknown);
        }
        command.armed = true;
    }
    // The only authorization is a physically cleared receipt from the paired POST.
    facts.post_muted = command.mute_relay.observed_by_pre(command.binding);
    let result = command.writer.qualified_block_with_render_clock(
        &mut command.stages,
        &mut command.gate,
        facts,
        render_clock,
        (&command.admission, observed),
        output,
    );
    if let WriteResult::Wrote { frames, .. } = result {
        command.attempted_output = true;
        // This precedes native return/publish; it is a candidate, not a certified physical write.
        command.last_render_end = render_clock.and_then(|mut clock| {
            clock.position = clock.end(frames)?;
            Some(clock)
        });
    }
    let waveform_completed = matches!(result, WriteResult::Wrote { finished: true, .. });
    if waveform_completed || matches!(command.stages.state(), StageState::Stopped(_)) {
        command.stopped = Some(waveform_completed);
        port.finish_block();
    }
    result
}

#[cfg(test)]
#[path = "n1835_quiet.rs"]
mod n1835_quiet;
