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
