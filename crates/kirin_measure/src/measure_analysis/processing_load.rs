//! Pure, non-RT D02 evidence admission and statistics. No timestamp capture.

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct HostBlockIdentity {
    pub pair_epoch: u64,
    /// Shared callback identity, not a counter separately invented on each side.
    pub callback_epoch: u64,
    pub sample_position: i64,
    pub sample_rate_hz: u32,
    pub frames: u32,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum HostScheduling {
    RealtimeWithoutLookahead,
    LookaheadOrOffline,
    Unknown,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct TimingEvidence {
    pub block: HostBlockIdentity,
    /// Caller must derive these from the actual thread and monotonic timebase.
    pub thread_key: u64,
    pub timebase_key: u64,
    pub monotonic_ns: u64,
    pub scheduling: HostScheduling,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct ProcessingLoadSample {
    duration_ns: u64,
    frames: u32,
    sample_rate_hz: u32,
    pair_epoch: u64,
    callback_epoch: u64,
    thread_key: u64,
    timebase_key: u64,
}

pub fn measure_interval(
    pre_finished: TimingEvidence,
    post_started: TimingEvidence,
) -> Option<ProcessingLoadSample> {
    let block = pre_finished.block;
    if block != post_started.block
        || block.pair_epoch == 0
        || block.callback_epoch == 0
        || block.frames == 0
        || block.sample_rate_hz == 0
        || pre_finished.thread_key == 0
        || pre_finished.thread_key != post_started.thread_key
        || pre_finished.timebase_key == 0
        || pre_finished.timebase_key != post_started.timebase_key
        || pre_finished.scheduling != HostScheduling::RealtimeWithoutLookahead
        || post_started.scheduling != HostScheduling::RealtimeWithoutLookahead
    {
        return None;
    }
    let duration_ns = post_started
        .monotonic_ns
        .checked_sub(pre_finished.monotonic_ns)?;
    (duration_ns != 0).then_some(ProcessingLoadSample {
        duration_ns,
        frames: block.frames,
        sample_rate_hz: block.sample_rate_hz,
        pair_epoch: block.pair_epoch,
        callback_epoch: block.callback_epoch,
        thread_key: pre_finished.thread_key,
        timebase_key: pre_finished.timebase_key,
    })
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct ProcessingLoadSummary {
    pub observations: usize,
    pub frames: u32,
    pub sample_rate_hz: u32,
    pub median_ms: f64,
    pub p99_ms: f64,
    pub median_budget_percent: f64,
    pub p99_budget_percent: f64,
}

/// Non-RT. Summarize a complete window against callback identities recorded
/// by the host-side observer. IDs need not be consecutive: only that observer
/// knows which callbacks belong to this pair and format. A missing first or
/// last callback must not be hidden by inferring the window from paired samples.
pub fn summarize_expected(
    samples: &[ProcessingLoadSample],
    expected_callbacks: &[u64],
) -> Option<ProcessingLoadSummary> {
    if samples.is_empty() || samples.len() != expected_callbacks.len() {
        return None;
    }
    let mut actual: Vec<_> = samples.iter().map(|sample| sample.callback_epoch).collect();
    let mut expected = expected_callbacks.to_vec();
    actual.sort_unstable();
    expected.sort_unstable();
    if actual != expected || expected[0] == 0 {
        return None;
    }
    summarize(samples)
}

/// Non-RT. A summary covers one pair, format, actual thread and timebase.
/// A reconfiguration or duplicate callback needs its own evidence, not a
/// percentile blending the old and new contexts.
pub fn summarize(samples: &[ProcessingLoadSample]) -> Option<ProcessingLoadSummary> {
    let first = samples.first()?;
    if samples.iter().any(|s| {
        s.frames != first.frames
            || s.sample_rate_hz != first.sample_rate_hz
            || s.pair_epoch != first.pair_epoch
            || s.thread_key != first.thread_key
            || s.timebase_key != first.timebase_key
    }) {
        return None;
    }
    let mut epochs: Vec<_> = samples.iter().map(|s| s.callback_epoch).collect();
    epochs.sort_unstable();
    if epochs.windows(2).any(|w| w[0] == w[1]) {
        return None;
    }
    let mut ordered: Vec<_> = samples.iter().map(|s| s.duration_ns).collect();
    ordered.sort_unstable();
    let n = ordered.len();
    let left = ordered[(n - 1) / 2] as f64;
    let right = ordered[n / 2] as f64;
    let median_ms = (left + right) * 0.5e-6;
    let p99_ms = ordered[n - n / 100 - 1] as f64 * 1e-6;
    let budget_ms = 1000.0 * f64::from(first.frames) / f64::from(first.sample_rate_hz);
    Some(ProcessingLoadSummary {
        observations: n,
        frames: first.frames,
        sample_rate_hz: first.sample_rate_hz,
        median_ms,
        p99_ms,
        median_budget_percent: 100.0 * median_ms / budget_ms,
        p99_budget_percent: 100.0 * p99_ms / budget_ms,
    })
}
