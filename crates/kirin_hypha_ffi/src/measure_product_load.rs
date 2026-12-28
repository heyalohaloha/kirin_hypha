//! Non-RT observation only; no arm, release, replay or receipt authority.
//! Bind the two edges to an independently sealed render interval, not the
//! project clock (which can repeat while the host transport is stopped).
use super::{size_of, KirinSignalTrialOwner, ProductCapture};
use kirin_measure::measure_processing_load::{
    auto_cpu_expected_blocks, measure_interval, summarize_auto_warm, HostBlockIdentity,
    HostScheduling, ProcessingLoadSummary, TimingEvidence, AUTO_CPU_MAX_BLOCKS,
};
use std::panic::{catch_unwind, AssertUnwindSafe};

#[repr(C)]
pub(super) struct CallbackLoad {
    expected: i64,
    pre_render: i64,
    post_render: i64,
    pre_project: i64,
    post_project: i64,
    pre_thread: u64,
    post_thread: u64,
    pre_started: u64,
    pre_ns: u64,
    post_ns: u64,
    rate: u32,
    frames: u32,
}
#[repr(C)]
pub(super) struct LoadSummary {
    median_ms: f64,
    p99_ms: f64,
    median_percent: f64,
    p99_percent: f64,
    observed: u64,
    reason: u64,
}
const _: () = assert!(size_of::<CallbackLoad>() == 88 && size_of::<LoadSummary>() == 48);

fn observe(
    p: &ProductCapture,
    blocks: &[CallbackLoad],
    scheduling: HostScheduling,
) -> Option<ProcessingLoadSummary> {
    let pair = &p.spec.pair;
    let host = pair.pre.host;
    let capture = p.capture.as_ref()?;
    let pre = p.phase.span.as_ref()?;
    let (start, end) = pre.range();
    let window = capture.host_span()?;
    if capture.binding() != p.binding
        || capture.capture_id().get() != pair.take
        || pre.trial() != p.binding.trial()
        || !pre.matches_program(&p.table)
        || start.source != window.source
        || start.epoch != p.spec.preparation
        || start.clock_id != pair.clock
        || start.epoch != window.epoch
        || start.clock_id != window.clock_id
        || start.position < 0
        || start.position < window.start
        || start.position >= end
        || pair.pre.process == 0
        || pair.pre.process != pair.post.process
        || host.frames == 0
        || host.frames != pair.post.host.frames
        || host.buffer != pair.post.host.buffer
        || host.rate != pair.post.host.rate
        || host.rate != capture.sample_rate_hz()
    {
        return None;
    }
    // The period of this chain is the callbacks that actually ran, not the
    // device buffer: Logic runs a 512-sample device in 1024-sample callbacks.
    // Complete callbacks in the sealed take, capped before considering what
    // was recorded. Never shrink the expectation to the observed list.
    let width = i64::from(host.frames);
    let count = auto_cpu_expected_blocks(
        u64::try_from(end.checked_sub(start.position)?).ok()?,
        host.frames,
    )?;
    if count != blocks.len()
        || start
            .position
            .checked_add((count as i64).checked_mul(width)?)?
            > window.end
    {
        return None;
    }
    let mut samples = Vec::with_capacity(blocks.len());
    let mut expected = Vec::with_capacity(blocks.len());
    for (i, b) in blocks.iter().enumerate() {
        let pos = start
            .position
            .checked_add(i64::try_from(i).ok()?.checked_mul(width)?)?;
        if b.expected != pos
            || b.pre_render != pos
            || b.post_render != pos
            || b.rate != host.rate
            || b.frames != host.frames
            || b.pre_project != b.post_project
        {
            return None;
        }
        let block = HostBlockIdentity {
            pair_epoch: pair.generation,
            callback_epoch: u64::try_from(pos.checked_add(width)?).ok()?,
            sample_position: pos,
            sample_rate_hz: host.rate,
            frames: host.frames,
        };
        // Both edges use steady_clock in nanoseconds in the same process.
        let edge = |thread_key, monotonic_ns| TimingEvidence {
            block,
            thread_key,
            monotonic_ns,
            scheduling,
            timebase_key: u64::from(pair.pre.process),
        };
        expected.push(block);
        samples.push(measure_interval(
            edge(b.pre_thread, b.pre_ns),
            edge(b.post_thread, b.post_ns),
        )?);
    }
    summarize_auto_warm(&samples, &expected)
}

const BLOCKS: usize = AUTO_CPU_MAX_BLOCKS;
const OFFLINE: u8 = 1;
const THREAD: u8 = 2;
const LOOKAHEAD: u8 = 3;
const COUNT: u8 = 4;
const BLOCK: u8 = 5;

// Product convention only, not a proof that a host never precomputes.
// Compare both callback entry clocks. The measured load, by contrast,
// starts after all PRE work and ends at POST entry.
// The written take, sync marker included: the result side counts over the same.
fn written_frames(p: &ProductCapture) -> Option<u64> {
    let (start, end) = p.phase.span.as_ref()?.range();
    u64::try_from(end.checked_sub(start.position)?).ok()
}

fn classify(
    blocks: &[CallbackLoad],
    fault: u8,
    expected: Option<usize>,
) -> Result<HostScheduling, u8> {
    if fault != 0 {
        return Err(if (OFFLINE..=BLOCK).contains(&fault) {
            fault
        } else {
            BLOCK
        });
    }
    if expected != Some(blocks.len()) || blocks.len() < 2 || blocks.len() > BLOCKS {
        return Err(COUNT);
    }
    let first = &blocks[0];
    if first.frames == 0 || !(8000..=384000).contains(&first.rate) {
        return Err(BLOCK);
    }
    let mut pre = [0_u64; BLOCKS - 1];
    let mut post = [0_u64; BLOCKS - 1];
    for (i, b) in blocks.iter().enumerate() {
        // PRE and POST of one block must share a thread: a hand-over between
        // them would add the host's own waiting to the chain's time. The next
        // block may run on another worker (Sonar rotates its pool); the clocks
        // below still refuse blocks that overlap or run ahead.
        if b.pre_thread == 0 || b.pre_thread != b.post_thread {
            return Err(THREAD);
        }
        let expected = first
            .expected
            .checked_add(i as i64 * i64::from(first.frames))
            .ok_or(BLOCK)?;
        if b.rate != first.rate
            || b.frames != first.frames
            || b.expected != expected
            || b.pre_render != expected
            || b.post_render != expected
            || b.pre_project != b.post_project
            || b.pre_started == 0
            || b.pre_started >= b.pre_ns
            || b.pre_ns >= b.post_ns
        {
            return Err(BLOCK);
        }
        if i != 0 {
            let prev = &blocks[i - 1];
            if prev.post_ns >= b.pre_started {
                return Err(BLOCK);
            }
            pre[i - 1] = b.pre_started - prev.pre_started;
            post[i - 1] = b.post_ns - prev.post_ns;
        }
    }
    // Use integer nanoseconds and rational bounds including exact endpoints.
    let period = u128::from(first.frames) * 1_000_000_000;
    let scale = |ns: u64| u128::from(ns) * u128::from(first.rate);
    let intervals = blocks.len() - 1;
    for clocks in [&mut pre, &mut post] {
        let data = &mut clocks[..intervals];
        data.sort_unstable();
        let p50 = scale(data[data.len() / 2]);
        let p01 = scale(data[(data.len() - 1) / 100]);
        // A host running ahead delivers most blocks back to back, which moves the median.
        // A shared WASAPI endpoint wakes on its own 10 ms clock: 512-frame blocks (10.67 ms)
        // then often come 5 ms apart at exactly real time (REAPER, 2,628 blocks, smallest
        // 0.43 of a block). The low end only refuses blocks that were not paced at all.
        if 10 * p50 < 9 * period || 10 * p50 > 11 * period || 4 * p01 < period {
            return Err(LOOKAHEAD);
        }
    }
    Ok(HostScheduling::RealtimeWithoutLookahead)
}

/// # Safety
/// Internal POST-only call after the RT ports have returned. The owner is
/// borrowed exclusively by the worker; views must be disjoint and valid.
/// Unknown scheduling yields no result; no fallback to display estimates.
#[no_mangle]
pub(super) unsafe extern "C" fn kirin_hypha_product_load_window(
    owner: *mut KirinSignalTrialOwner,
    blocks: *const CallbackLoad,
    stride: u32,
    count: u32,
    fault: u8,
    out: *mut LoadSummary,
    bytes: u32,
) -> bool {
    catch_unwind(AssertUnwindSafe(|| {
        if stride as usize != size_of::<CallbackLoad>()
            || bytes as usize != size_of::<LoadSummary>()
            || count as usize > BLOCKS
            || blocks.is_null()
            || !blocks.is_aligned()
            || owner.is_null()
            || !owner.is_aligned()
            || out.is_null()
            || !out.is_aligned()
        {
            return false;
        }
        let Some(p) = (unsafe { &mut *owner }).product.as_mut() else {
            return false;
        };
        let records = unsafe { std::slice::from_raw_parts(blocks, count as usize) };
        let written = written_frames(p);
        let expected =
            written.and_then(|n| auto_cpu_expected_blocks(n, p.spec.pair.pre.host.frames));
        let measured =
            classify(records, fault, expected).and_then(|s| observe(p, records, s).ok_or(BLOCK));
        if let Some(run) = p.phase.journey.as_mut() {
            run.note_timing(p.spec.pair.take, written.unwrap_or(0), measured);
        }
        let result = match measured {
            Ok(s) => LoadSummary {
                median_ms: s.median_ms,
                p99_ms: s.p99_ms,
                median_percent: s.median_budget_percent,
                p99_percent: s.p99_budget_percent,
                observed: s.observations as u64,
                reason: 0,
            },
            Err(reason) => LoadSummary {
                median_ms: f64::NAN,
                p99_ms: f64::NAN,
                median_percent: f64::NAN,
                p99_percent: f64::NAN,
                observed: 0,
                reason: u64::from(reason),
            },
        };
        let qualified = measured.is_ok();
        unsafe { out.write(result) };
        qualified
    }))
    .unwrap_or(false)
}

#[cfg(test)]
#[path = "measure_product_load_count_tests.rs"]
mod count_tests;
