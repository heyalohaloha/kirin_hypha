//! U04 PRE single-block copy. The executable audio callback is not bound here.
//! On the shipping host/format policy (empty) this always preserves output.
use crate::measure_probe_gate::qualification::{ApprovedProbeRoute, ProbeCallbackFormat};
use crate::measure_probe_gate::{
    BlockEvidence, Decision, ProbeGate, ProbeOutputSample, ProbeRenderClock, Withhold,
};
use crate::measure_probe_signal::ProbeTable;
use crate::measure_probe_stages::{ProbeStages, StageState, Trial, VerdictEvidence};
use std::sync::Arc;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum WriteResult {
    PassThrough(Withhold),
    Wrote { frames: u32, finished: bool },
}

/// A PRE indicator is available only after this trial emitted a block.
/// Render the existing TEST SIGNAL label and Stop control, not a new entry.
#[derive(Clone, Copy, Debug, PartialEq)]
struct ActiveTestSignal {
    pub trial: Trial,
    pub peak_linear: f32,
}

/// PRE can show the actual written peak and wire Stop to the same trial.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct TestSignalReadout {
    pub stop_trial: Trial,
    pub emitted_peak_dbfs: Option<f32>,
}

impl ActiveTestSignal {
    /// Non-RT presentation only. A zero block is not displayed as its
    /// configured peak (or a made-up finite floor).
    pub fn readout(self) -> TestSignalReadout {
        let emitted_peak_dbfs = (self.peak_linear.is_finite() && self.peak_linear > 0.0)
            .then(|| 20.0 * self.peak_linear.log10());
        TestSignalReadout {
            stop_trial: self.trial,
            emitted_peak_dbfs,
        }
    }
}

/// Copy-only PRE display observation. The caller uses the same monotonic
/// clock as BlockEvidence and replaces this snapshot after every callback,
/// including None on stop or loss of output.
#[derive(Clone, Copy, Debug, PartialEq)]
struct TestSignalSnapshot {
    active: ActiveTestSignal,
    observed_ns: u64,
    valid_for_ns: u64,
}

impl TestSignalSnapshot {
    /// A suspended callback must not leave TEST SIGNAL and its level visible.
    /// The caller supplies a timestamp on the same clock; reversal fails closed.
    fn at(self, now_ns: u64) -> Option<ActiveTestSignal> {
        let age = now_ns.checked_sub(self.observed_ns)?;
        (age <= self.valid_for_ns).then_some(self.active)
    }
    fn readout_for(self, current: StageState, now_ns: u64) -> Option<TestSignalReadout> {
        if current != StageState::Checking(self.active.trial) {
            return None;
        }
        self.at(now_ns).map(ActiveTestSignal::readout)
    }

    #[cfg(test)]
    fn readout_at(self, now_ns: u64) -> Option<TestSignalReadout> {
        self.at(now_ns).map(ActiveTestSignal::readout)
    }
}

/// Actual PRE output, not a selection, consent, POST arrival, or leak proof.
/// Private fields prevent a worker from replacing this with a reference table.
pub struct WrittenProbeSpan {
    trial: Trial,
    start: ProbeRenderClock,
    end: i64,
    program_digest: [u8; 32],
}

impl WrittenProbeSpan {
    pub fn trial(&self) -> Trial {
        self.trial
    }
    pub fn range(&self) -> (ProbeRenderClock, i64) {
        (self.start, self.end)
    }
    pub fn matches_program(&self, program: &ProbeTable) -> bool {
        self.matches_program_digest(program.program_digest())
    }

    pub fn matches_program_digest(&self, digest: [u8; 32]) -> bool {
        self.program_digest == digest
    }
}

enum ProbeWaveform<'a> {
    Borrowed(&'a ProbeTable),
    Owned(Arc<ProbeTable>),
}

impl AsRef<ProbeTable> for ProbeWaveform<'_> {
    fn as_ref(&self) -> &ProbeTable {
        match self {
            Self::Borrowed(table) => table,
            Self::Owned(table) => table.as_ref(),
        }
    }
}

pub struct PreparedProbeWrite<'a> {
    trial: Trial,
    table: ProbeWaveform<'a>,
    program_digest: [u8; 32],
    offset: usize,
    last_emitted_peak: Option<f32>,
    emitted_this_trial: bool,
    emitted_span: Option<WrittenProbeSpan>,
    snapshot: Option<TestSignalSnapshot>,
    snapshot_press: Option<u64>,
}

impl PreparedProbeWrite<'static> {
    /// Construct and retire on the non-RT owner. The callback only borrows
    /// this prepared writer; it does not clone or drop its waveform.
    pub fn prepare_owned(trial: Trial, table: Arc<ProbeTable>) -> Option<Self> {
        Self::prepare_storage(trial, ProbeWaveform::Owned(table))
    }
}

impl<'a> PreparedProbeWrite<'a> {
    /// Verify the completed table and its level before entering the callback.
    pub fn prepare_offline(trial: Trial, table: &'a ProbeTable) -> Option<Self> {
        Self::prepare_storage(trial, ProbeWaveform::Borrowed(table))
    }

    fn prepare_storage(trial: Trial, storage: ProbeWaveform<'a>) -> Option<Self> {
        let table = storage.as_ref();
        if !(-12_000..=0).contains(&trial.peak_cdbfs) || trial.ordinal == 0 {
            return None;
        }
        let cap = 10.0f64.powf(f64::from(trial.peak_cdbfs) / 2000.0) as f32;
        if table.samples().is_empty()
            || table
                .samples()
                .iter()
                .chain(table.right_samples().into_iter().flatten())
                .any(|value| !value.is_finite() || value.abs() > cap)
        {
            return None;
        }
        Some(Self {
            trial,
            program_digest: table.program_digest(),
            table: storage,
            offset: 0,
            last_emitted_peak: None,
            emitted_this_trial: false,
            emitted_span: None,
            snapshot: None,
            snapshot_press: None,
        })
    }

    /// Read from the callback owner after the previous block. Queued or
    /// merely armed work cannot show an active indicator.
    fn active_test_signal(&self, stages: &ProbeStages) -> Option<ActiveTestSignal> {
        if stages.state() != StageState::Checking(self.trial) {
            return None;
        }
        self.last_emitted_peak.map(|peak_linear| ActiveTestSignal {
            trial: self.trial,
            peak_linear,
        })
    }

    /// A copied observation requires the original callback owner's gate,
    /// still on the same press, exact trial, and monotonic clock.
    pub fn test_signal_readout(
        &self,
        stages: &ProbeStages,
        gate: &ProbeGate,
        now_ns: u64,
    ) -> Option<TestSignalReadout> {
        let (snapshot, press) = self.snapshot.zip(self.snapshot_press)?;
        if stages.checking_press(self.trial) != Some(press)
            || gate.owning_signal_press(self.trial.route) != Some(press)
        {
            return None;
        }
        snapshot.readout_for(stages.state(), now_ns)
    }

    #[cfg(test)]
    fn test_signal_snapshot(&self, stages: &ProbeStages) -> Option<TestSignalSnapshot> {
        self.active_test_signal(stages)?;
        self.snapshot
    }

    /// Consume Stop on the callback owner. A click made during output can
    /// arrive just after the final block concealed the indicator; while the
    /// same trial is still checking, it must cancel the pending verdict.
    pub fn stop_test_signal(
        &mut self,
        stages: &mut ProbeStages,
        gate: &mut ProbeGate,
        expected: Trial,
    ) -> bool {
        let Some(press) = stages.checking_press(expected) else {
            return false;
        };
        if self.trial != expected || !self.emitted_this_trial || !stages.interrupt(expected) {
            return false;
        }
        self.last_emitted_peak = None;
        self.snapshot = None;
        self.snapshot_press = None;
        if gate.owning_signal_press(expected.route) == Some(press) {
            gate.stop_exact(expected.route);
        }
        true
    }

    /// Deliver the exact trial's independent observation through the writer.
    /// Success requires all planned samples; definite early hazards still stop.
    pub fn conclude_observed_trial(
        &mut self,
        stages: &mut ProbeStages,
        gate: &mut ProbeGate,
        evidence: VerdictEvidence,
    ) -> bool {
        self.finish_write(stages, gate, evidence, None)
    }

    pub fn conclude_product_trial(
        &mut self,
        stages: &mut ProbeStages,
        gate: &mut ProbeGate,
        evidence: VerdictEvidence,
        observation: crate::measure_probe_stages::WitnessObservation,
        action: u64,
    ) -> bool {
        self.finish_write(stages, gate, evidence, Some((observation, action)))
    }

    fn finish_write(
        &mut self,
        stages: &mut ProbeStages,
        gate: &mut ProbeGate,
        evidence: VerdictEvidence,
        product: Option<(crate::measure_probe_stages::WitnessObservation, u64)>,
    ) -> bool {
        let Some(press) = stages.checking_press(evidence.trial) else {
            return false;
        };
        if self.trial != evidence.trial || !self.emitted_this_trial {
            return false;
        }
        let complete = self.offset == self.table.as_ref().samples().len();
        let accepted = match product {
            Some((tag, action)) => stages.conclude_product_write(evidence, complete, tag, action),
            None => stages.conclude_after_write(evidence, complete),
        };
        if !accepted {
            return false;
        }
        if matches!(stages.state(), StageState::Stopped(_))
            && gate.owning_signal_press(self.trial.route) == Some(press)
        {
            gate.stop_exact(self.trial.route);
        }
        self.last_emitted_peak = None;
        self.snapshot = None;
        self.snapshot_press = None;
        true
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
        self.block_using(stages, gate, facts, None, output)
    }

    fn block_using<Sample: ProbeOutputSample>(
        &mut self,
        stages: &mut ProbeStages,
        gate: &mut ProbeGate,
        facts: BlockEvidence,
        qualification: Option<(&ApprovedProbeRoute, ProbeCallbackFormat)>,
        output: &mut [&mut [Sample]],
    ) -> WriteResult {
        self.last_emitted_peak = None;
        self.snapshot = None;
        self.snapshot_press = None;
        let Some(press) = stages.checking_press(self.trial) else {
            // A stale writer may not stop a newer trial or its gate.
            return WriteResult::PassThrough(Withhold::RouteChanged);
        };
        if self.offset >= self.table.as_ref().samples().len() {
            // The gate was closed at completion; await the separate verdict.
            return WriteResult::PassThrough(Withhold::NotRequested);
        }
        if gate.owning_signal_press(self.trial.route) != Some(press) {
            stages.withhold_trial(self.trial, Withhold::NotRequested);
            return WriteResult::PassThrough(Withhold::NotRequested);
        }
        if facts.route != Some(self.trial.route)
            || facts.sample_rate != self.table.as_ref().rate_hz()
        {
            stages.withhold_trial(self.trial, Withhold::RouteChanged);
            gate.stop_exact(self.trial.route);
            return WriteResult::PassThrough(Withhold::RouteChanged);
        }
        if !(1..=4096).contains(&facts.frames)
            || !(1..=2).contains(&output.len())
            || (self.table.as_ref().right_samples().is_some() && output.len() != 2)
            || output
                .iter()
                .any(|channel| channel.len() != facts.frames as usize)
        {
            stages.withhold_trial(self.trial, Withhold::StateUnknown);
            gate.stop_exact(self.trial.route);
            return WriteResult::PassThrough(Withhold::StateUnknown);
        }
        let decision = if let Some((admission, observed)) = qualification {
            if output.len() != usize::from(observed.format.channels) {
                stages.withhold_trial(self.trial, Withhold::StateUnknown);
                gate.stop_exact(self.trial.route);
                return WriteResult::PassThrough(Withhold::StateUnknown);
            }
            gate.qualified_block(facts, admission, observed)
        } else {
            gate.block(facts)
        };
        let result = self.copy_authorized(decision, output, facts.frames);
        match result {
            WriteResult::PassThrough(reason) => {
                stages.withhold_trial(self.trial, reason);
            }
            WriteResult::Wrote { finished: true, .. } => {
                gate.finish_exact(self.trial.route);
            }
            WriteResult::Wrote { .. } => {
                self.snapshot = self.snapshot_for_block(stages, facts.callback_ns, facts.frames);
                self.snapshot_press = gate.owning_signal_press(self.trial.route);
            }
        }
        result
    }

    /// Detached development caller. Render clock proof is supplemental:
    /// the ordinary PRE gate still owns every audio write.
    pub fn block_with_render_clock(
        &mut self,
        stages: &mut ProbeStages,
        gate: &mut ProbeGate,
        facts: BlockEvidence,
        render_clock: Option<ProbeRenderClock>,
        output: &mut [&mut [f32]],
    ) -> WriteResult {
        self.block_with_clock_using(stages, gate, facts, render_clock, None, output)
    }

    /// Product PRE uses the same stage/mute/render proof as the detached path,
    /// and also requires this callback's exact admitted host configuration.
    pub fn qualified_block_with_render_clock<Sample: ProbeOutputSample>(
        &mut self,
        stages: &mut ProbeStages,
        gate: &mut ProbeGate,
        facts: BlockEvidence,
        render_clock: Option<ProbeRenderClock>,
        qualification: (&ApprovedProbeRoute, ProbeCallbackFormat),
        output: &mut [&mut [Sample]],
    ) -> WriteResult {
        self.block_with_clock_using(
            stages,
            gate,
            facts,
            render_clock,
            Some(qualification),
            output,
        )
    }

    fn block_with_clock_using<Sample: ProbeOutputSample>(
        &mut self,
        stages: &mut ProbeStages,
        gate: &mut ProbeGate,
        facts: BlockEvidence,
        render_clock: Option<ProbeRenderClock>,
        qualification: Option<(&ApprovedProbeRoute, ProbeCallbackFormat)>,
        output: &mut [&mut [Sample]],
    ) -> WriteResult {
        let emitted_before = self.offset;
        if self.offset < self.table.as_ref().samples().len()
            && stages.state() == StageState::Checking(self.trial)
            && render_clock.is_none_or(|clock| {
                clock.end(facts.frames).is_none()
                    || (emitted_before != 0
                        && self.emitted_span.as_ref().is_none_or(|span| {
                            span.end != clock.position
                                || span.start.source != clock.source
                                || span.start.clock_id != clock.clock_id
                                || span.start.epoch != clock.epoch
                                || span.end.checked_sub(span.start.position)
                                    != Some(emitted_before as i64)
                        }))
            })
        {
            self.emitted_span = None;
            self.last_emitted_peak = None;
            self.snapshot = None;
            self.snapshot_press = None;
            let press = stages.checking_press(self.trial);
            stages.withhold_trial(self.trial, Withhold::StateUnknown);
            if press.is_some() && gate.owning_signal_press(self.trial.route) == press {
                gate.stop_exact(self.trial.route);
            }
            return WriteResult::PassThrough(Withhold::StateUnknown);
        }
        let result = self.block_using(stages, gate, facts, qualification, output);
        let WriteResult::Wrote { frames, .. } = result else {
            if stages.state() != StageState::Checking(self.trial) {
                self.emitted_span = None;
            }
            return result;
        };
        let current = render_clock.and_then(|clock| {
            let end = clock.end(frames)?;
            if emitted_before == 0 {
                return Some(WrittenProbeSpan {
                    trial: self.trial,
                    start: clock,
                    end,
                    program_digest: self.program_digest,
                });
            }
            let span = self.emitted_span.take()?;
            let prior_frames = span.end.checked_sub(span.start.position)?;
            (prior_frames == emitted_before as i64
                && span.end == clock.position
                && span.start.clock_id == clock.clock_id
                && span.start.epoch == clock.epoch
                && span.start.source == clock.source)
                .then_some(WrittenProbeSpan { end, ..span })
        });
        self.emitted_span = current;
        result
    }

    /// One receipt only after the actual complete output, while the same
    /// trial is still current. It is not allowed to jump the verdict gate.
    pub fn take_written_span(&mut self, stages: &ProbeStages) -> Option<WrittenProbeSpan> {
        if self.offset != self.table.as_ref().samples().len()
            || stages.state() != StageState::Checking(self.trial)
        {
            return None;
        }
        let span = self.emitted_span.take()?;
        (span.end.checked_sub(span.start.position) == Some(self.offset as i64)).then_some(span)
    }

    fn snapshot_for_block(
        &self,
        stages: &ProbeStages,
        callback_ns: Option<u64>,
        frames: u32,
    ) -> Option<TestSignalSnapshot> {
        let active = self.active_test_signal(stages)?;
        let observed_ns = callback_ns.filter(|&time| time > 0)?;
        let callback_span_ns =
            u64::from(frames) * 1_000_000_000 / u64::from(self.table.as_ref().rate_hz());
        Some(TestSignalSnapshot {
            active,
            observed_ns,
            // Use the gate's callback-continuity window, not a new UI delay.
            valid_for_ns: (callback_span_ns * 4).max(100_000_000),
        })
    }

    fn copy_authorized<Sample: ProbeOutputSample>(
        &mut self,
        decision: Decision,
        output: &mut [&mut [Sample]],
        frames: u32,
    ) -> WriteResult {
        if let Decision::PassThrough(reason) = decision {
            return WriteResult::PassThrough(reason);
        }
        let end = (self.offset + frames as usize).min(self.table.as_ref().samples().len());
        let table = self.table.as_ref();
        let count = end - self.offset;
        let mut peak = 0.0_f32;
        for (index, channel) in output.iter_mut().enumerate() {
            let source = if index == 1 {
                table.right_samples().unwrap_or(table.samples())
            } else {
                table.samples()
            };
            for (out, &sample) in channel.iter_mut().zip(&source[self.offset..end]) {
                *out = Sample::from_probe(sample);
                peak = peak.max(sample.abs());
            }
        }
        self.emitted_this_trial |= count > 0;
        self.offset = end;
        self.last_emitted_peak = (end < table.samples().len()).then_some(peak);
        WriteResult::Wrote {
            frames: count as u32,
            finished: end == self.table.as_ref().samples().len(),
        }
    }
}

#[cfg(test)]
mod tests;
