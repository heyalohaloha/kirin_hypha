//! A prepared SIGNAL PRE callback command. No I/O or allocation in the callback.
use super::SignalAudioPort;
use kirin_measure::{
    measure_probe_gate::{
        qualification::{ApprovedProbeRoute, ProbeCallbackFormat, ProbePrecision},
        BlockEvidence, ProbeGate, ProbeRenderClock, ProbeRunBinding, Withhold,
    },
    measure_probe_signal::ProbeTable,
    measure_probe_stages::{ProbeStages, StageState, VerdictEvidence},
    measure_probe_write::{PreparedProbeWrite, WriteResult, WrittenProbeSpan},
};
use std::sync::Arc;

/// The non-RT owner issues the explicit press and an existing exact-route
/// admission before submitting this immutable waveform/one-trial command.
pub struct PreparedSignalPre {
    admission: Arc<ApprovedProbeRoute>,
    binding: ProbeRunBinding,
    stopped: Option<bool>,
    gate: ProbeGate,
    stages: ProbeStages,
    writer: PreparedProbeWrite<'static>,
}

/// Created only when the callback actually removed this exact PRE command.
/// It authorizes only safe tail handling, not publication or unmute.
pub struct SignalPreStopped {
    binding: ProbeRunBinding,
    waveform_completed: bool,
}

impl SignalPreStopped {
    pub(crate) fn completion(&self, binding: ProbeRunBinding) -> Option<bool> {
        (self.binding == binding).then_some(self.waveform_completed)
    }
}

impl PreparedSignalPre {
    pub fn prepare(
        admission: Arc<ApprovedProbeRoute>,
        observed: ProbeCallbackFormat,
        mut stages: ProbeStages,
        binding: ProbeRunBinding,
        explicit_press: u64,
        table: Arc<ProbeTable>,
    ) -> Option<Self> {
        let StageState::AwaitingPress(trial) = stages.state() else {
            return None;
        };
        if trial != binding.trial()
            || observed.format.precision != ProbePrecision::Float
            || !admission.admits_pre(trial.route, observed)
        {
            return None;
        }
        let writer = PreparedProbeWrite::prepare_owned(trial, table)?;
        let mut gate = ProbeGate::default();
        if !stages.press(explicit_press, trial) || !gate.press(explicit_press, trial.route) {
            return None;
        }
        Some(Self {
            admission,
            binding,
            stopped: None,
            gate,
            stages,
            writer,
        })
    }

    /// The returned command may yield its actual written span off RT.
    pub fn take_written_span(&mut self) -> Option<WrittenProbeSpan> {
        self.writer.take_written_span(&self.stages)
    }

    pub fn take_stop_receipt(&mut self) -> Option<SignalPreStopped> {
        Some(SignalPreStopped {
            binding: self.binding,
            waveform_completed: self.stopped.take()?,
        })
    }

    /// Consume the returned writer, never an active audio callback, with the
    /// separately gathered safety verdict.
    pub fn conclude(mut self, evidence: VerdictEvidence) -> Option<ProbeStages> {
        self.writer
            .conclude_observed_trial(&mut self.stages, &mut self.gate, evidence)
            .then_some(self.stages)
    }
}

/// Called with the prepared native callback facts. An output takeover or
/// lost physical clock is not equivalent to the last accepted observation.
pub fn apply_pre_block(
    port: &mut SignalAudioPort<PreparedSignalPre>,
    observed: ProbeCallbackFormat,
    facts: BlockEvidence,
    render_clock: Option<ProbeRenderClock>,
    output_reserved_elsewhere: bool,
    output: &mut [&mut [f32]],
) -> WriteResult {
    let Some((command, live)) = port.current_for_post_drain() else {
        return WriteResult::PassThrough(Withhold::NotRequested);
    };
    if !live || output_reserved_elsewhere {
        if let StageState::Checking(trial) = command.stages.state() {
            command.stages.interrupt(trial);
            command.gate.stop();
        }
        command.stopped = Some(false);
        port.finish_block();
        return WriteResult::PassThrough(Withhold::RouteChanged);
    }
    let result = command.writer.qualified_block_with_render_clock(
        &mut command.stages,
        &mut command.gate,
        facts,
        render_clock,
        (&command.admission, observed),
        output,
    );
    let waveform_completed = matches!(result, WriteResult::Wrote { finished: true, .. });
    if waveform_completed || matches!(command.stages.state(), StageState::Stopped(_)) {
        command.stopped = Some(waveform_completed);
        port.finish_block();
    }
    result
}
