//! U04 PRE single-block copy. The executable audio callback is not bound here.
//! On the shipping host/format policy (empty) this always preserves output.
use crate::measure_probe_gate::{BlockEvidence, Decision, ProbeGate, Withhold};
use crate::measure_probe_signal::ProbeTable;
use crate::measure_probe_stages::{ProbeStages, StageState, Trial};

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum WriteResult {
    PassThrough(Withhold),
    Wrote { frames: u32, finished: bool },
}

pub struct PreparedProbeWrite<'a> {
    trial: Trial,
    table: &'a ProbeTable,
    offset: usize,
}

impl<'a> PreparedProbeWrite<'a> {
    /// Verify the completed table and its level before entering the callback.
    pub fn prepare_offline(trial: Trial, table: &'a ProbeTable) -> Option<Self> {
        if !(-12_000..=0).contains(&trial.peak_cdbfs) || trial.ordinal == 0 {
            return None;
        }
        let cap = 10.0f64.powf(f64::from(trial.peak_cdbfs) / 2000.0) as f32;
        if table.samples().is_empty()
            || table
                .samples()
                .iter()
                .any(|value| !value.is_finite() || value.abs() > cap)
        {
            return None;
        }
        Some(Self {
            trial,
            table,
            offset: 0,
        })
    }

    /// Operates only on a verified complete block, with no allocation or I/O.
    /// A disallowed block never writes, even on interruption during a probe.
    pub fn block(
        &mut self,
        stages: &mut ProbeStages,
        gate: &mut ProbeGate,
        facts: BlockEvidence,
        output: &mut [&mut [f32]],
    ) -> WriteResult {
        if stages.state() != StageState::Checking(self.trial) {
            // A stale writer may not stop a newer trial or its gate.
            return WriteResult::PassThrough(Withhold::RouteChanged);
        }
        if facts.route != Some(self.trial.route) || facts.sample_rate != self.table.rate_hz() {
            stages.interrupt(self.trial);
            gate.stop();
            return WriteResult::PassThrough(Withhold::RouteChanged);
        }
        if self.offset >= self.table.samples().len() {
            // The gate was closed at completion; await the separate verdict.
            return WriteResult::PassThrough(Withhold::NotRequested);
        }
        if !(1..=4096).contains(&facts.frames)
            || !(1..=2).contains(&output.len())
            || output
                .iter()
                .any(|channel| channel.len() != facts.frames as usize)
        {
            stages.interrupt(self.trial);
            gate.stop();
            return WriteResult::PassThrough(Withhold::StateUnknown);
        }
        let result = self.copy_authorized(gate.block(facts), output, facts.frames);
        match result {
            WriteResult::PassThrough(_) => {
                stages.interrupt(self.trial);
            }
            WriteResult::Wrote { finished: true, .. } => {
                gate.finish_exact(self.trial.route);
            }
            WriteResult::Wrote { .. } => {}
        }
        result
    }

    fn copy_authorized(
        &mut self,
        decision: Decision,
        output: &mut [&mut [f32]],
        frames: u32,
    ) -> WriteResult {
        if let Decision::PassThrough(reason) = decision {
            return WriteResult::PassThrough(reason);
        }
        let end = (self.offset + frames as usize).min(self.table.samples().len());
        let slice = &self.table.samples()[self.offset..end];
        for channel in output {
            channel[..slice.len()].copy_from_slice(slice);
        }
        self.offset = end;
        WriteResult::Wrote {
            frames: slice.len() as u32,
            finished: end == self.table.samples().len(),
        }
    }
}

#[cfg(test)]
mod tests;
