//! A prepared SIGNAL PRE callback command. No I/O or allocation in the callback.
use super::SignalAudioPort;
use kirin_measure::{
    measure_probe_gate::{
        qualification::{ApprovedProbeRoute, ProbeCallbackFormat},
        BlockEvidence, ProbeGate, ProbeRenderClock, Withhold,
    },
    measure_probe_signal::ProbeTable,
    measure_probe_stages::{ProbeStages, StageState},
    measure_probe_write::{PreparedProbeWrite, WriteResult, WrittenProbeSpan},
};
use std::sync::Arc;

/// The non-RT owner issues the explicit press and an existing exact-route
/// admission before submitting this immutable waveform/one-trial command.
pub struct PreparedSignalPre {
    admission: Arc<ApprovedProbeRoute>,
    gate: ProbeGate,
    stages: ProbeStages,
    writer: PreparedProbeWrite<'static>,
}

impl PreparedSignalPre {
    pub fn prepare(
        admission: Arc<ApprovedProbeRoute>,
        observed: ProbeCallbackFormat,
        mut stages: ProbeStages,
        explicit_press: u64,
        table: Arc<ProbeTable>,
    ) -> Option<Self> {
        let StageState::AwaitingPress(trial) = stages.state() else {
            return None;
        };
        if !admission.admits_pre(trial.route, observed) {
            return None;
        }
        let writer = PreparedProbeWrite::prepare_owned(trial, table)?;
        let mut gate = ProbeGate::default();
        if !stages.press(explicit_press, trial) || !gate.press(explicit_press, trial.route) {
            return None;
        }
        Some(Self {
            admission,
            gate,
            stages,
            writer,
        })
    }

    /// The returned command may yield its actual written span off RT.
    pub fn take_written_span(&mut self) -> Option<WrittenProbeSpan> {
        self.writer.take_written_span(&self.stages)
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
    let Some(command) = port.current_at_block() else {
        return WriteResult::PassThrough(Withhold::NotRequested);
    };
    if output_reserved_elsewhere {
        if let StageState::Checking(trial) = command.stages.state() {
            command.stages.interrupt(trial);
            command.gate.stop();
        }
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
    if matches!(result, WriteResult::Wrote { finished: true, .. })
        || matches!(command.stages.state(), StageState::Stopped(_))
    {
        port.finish_block();
    }
    result
}
