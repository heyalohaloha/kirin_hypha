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
    /// Zero is the unobserved native stamp; it must not become a measured interval.
    pub monotonic_ns: u64,
    pub scheduling: HostScheduling,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct ProcessingLoadSample {
    duration_ns: u64,
    start_ns: u64,
    end_ns: u64,
    block: HostBlockIdentity,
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
        || !(8_000..=384_000).contains(&block.sample_rate_hz)
        || block
            .sample_position
            .checked_add(i64::from(block.frames))
            .is_none()
        || pre_finished.thread_key == 0
        || pre_finished.thread_key != post_started.thread_key
        || pre_finished.timebase_key == 0
        || pre_finished.timebase_key != post_started.timebase_key
        || pre_finished.scheduling != HostScheduling::RealtimeWithoutLookahead
        || post_started.scheduling != HostScheduling::RealtimeWithoutLookahead
        || pre_finished.monotonic_ns == 0
        || post_started.monotonic_ns == 0
    {
        return None;
    }
    let duration_ns = post_started
        .monotonic_ns
        .checked_sub(pre_finished.monotonic_ns)?;
    (duration_ns != 0).then_some(ProcessingLoadSample {
        duration_ns,
        start_ns: pre_finished.monotonic_ns,
        end_ns: post_started.monotonic_ns,
        block,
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

/// Upper cap of the bounded AUTO side observer; the audio path never grows it.
pub const AUTO_CPU_MAX_BLOCKS: usize = 200;
/// A complete shorter window still needs 79 cadence intervals. At n < 100,
/// the existing empirical P99 becomes the observed maximum, not a population bound.
pub const AUTO_CPU_MIN_BLOCKS: usize = 80;
pub const AUTO_CPU_WARMUP_BLOCKS: usize = 8;

pub fn auto_cpu_expected_blocks(sealed_frames: u64, callback_frames: u32) -> Option<usize> {
    let complete = sealed_frames
        .checked_div(u64::from(callback_frames))?
        .min(AUTO_CPU_MAX_BLOCKS as u64);
    (complete >= (AUTO_CPU_MIN_BLOCKS + AUTO_CPU_WARMUP_BLOCKS) as u64).then_some(complete as usize)
}

/// Non-RT. Summarize a complete window against callback identities recorded
/// by the host-side observer. IDs need not be consecutive: only that observer
/// knows which callbacks belong to this pair and format. A missing first or
/// last callback must not be hidden by inferring the window from paired samples.
pub fn summarize_expected(
    samples: &[ProcessingLoadSample],
    expected_callbacks: &[HostBlockIdentity],
) -> Option<ProcessingLoadSummary> {
    if samples.is_empty() || samples.len() != expected_callbacks.len() {
        return None;
    }
    let mut actual: Vec<_> = samples.iter().map(|sample| sample.block).collect();
    let mut expected = expected_callbacks.to_vec();
    actual.sort_unstable_by_key(|block| block.callback_epoch);
    expected.sort_unstable_by_key(|block| block.callback_epoch);
    if actual != expected
        || expected[0].callback_epoch == 0
        || expected
            .windows(2)
            .any(|w| w[0].callback_epoch == w[1].callback_epoch)
    {
        return None;
    }
    summarize(samples)
}

/// Keep the raw sealed count for the existing file schema. All raw
/// callbacks are proved; only the initial eight physical blocks are excluded
/// from the statistics. The end of the sealed observation never moves.
pub fn summarize_auto_warm(
    samples: &[ProcessingLoadSample],
    expected: &[HostBlockIdentity],
) -> Option<ProcessingLoadSummary> {
    if samples.len() < AUTO_CPU_MIN_BLOCKS + AUTO_CPU_WARMUP_BLOCKS {
        return None;
    }
    let full = summarize_expected(samples, expected)?;
    let mut warm = summarize_expected(
        &samples[AUTO_CPU_WARMUP_BLOCKS..],
        &expected[AUTO_CPU_WARMUP_BLOCKS..],
    )?;
    warm.observations = full.observations;
    Some(warm)
}

/// A summary covers one pair, format and timebase. Each interval began and
/// ended on one thread (measure_interval); a host may hand whole blocks to
/// different workers of its pool, one block after another.
/// Only summarize_expected may enter; counts or the sample list alone
/// cannot attest to the whole observation interval.
fn summarize(samples: &[ProcessingLoadSample]) -> Option<ProcessingLoadSummary> {
    let first = samples.first()?;
    if samples.iter().any(|s| {
        s.block.frames != first.block.frames
            || s.block.sample_rate_hz != first.block.sample_rate_hz
            || s.block.pair_epoch != first.block.pair_epoch
            || s.timebase_key != first.timebase_key
    }) {
        return None;
    }
    let mut chronological: Vec<_> = samples.iter().collect();
    chronological.sort_unstable_by_key(|sample| sample.start_ns);
    // Blocks run one after another, whichever worker took them, so their
    // intervals cannot overlap. Even with fresh callback IDs, a backwards, overlapping or gapped sample span is not one
    // uninterrupted measurement window (e.g. a loop, seek or dropped block).
    if chronological.windows(2).any(|pair| {
        let [previous, next] = pair else { return true };
        let end = previous
            .block
            .sample_position
            .checked_add(i64::from(previous.block.frames));
        previous.end_ns > next.start_ns || end != Some(next.block.sample_position)
    }) {
        return None;
    }
    let mut ordered: Vec<_> = samples.iter().map(|s| s.duration_ns).collect();
    ordered.sort_unstable();
    let n = ordered.len();
    let left = ordered[(n - 1) / 2] as f64;
    let right = ordered[n / 2] as f64;
    let median_ms = (left + right) * 0.5e-6;
    let p99_ms = ordered[n - n / 100 - 1] as f64 * 1e-6;
    let budget_ms = 1000.0 * f64::from(first.block.frames) / f64::from(first.block.sample_rate_hz);
    Some(ProcessingLoadSummary {
        observations: n,
        frames: first.block.frames,
        sample_rate_hz: first.block.sample_rate_hz,
        median_ms,
        p99_ms,
        median_budget_percent: 100.0 * median_ms / budget_ms,
        p99_budget_percent: 100.0 * p99_ms / budget_ms,
    })
}
