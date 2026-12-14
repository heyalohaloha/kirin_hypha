//! Non-RT observation only; no arm, release, replay or receipt authority.
//! Bind the two edges to an independently sealed render interval, not the
//! project clock (which can repeat while the host transport is stopped).
use super::{size_of, KirinSignalTrialOwner, ProductCapture};
use kirin_measure::measure_processing_load::{
    measure_interval, summarize_expected, HostBlockIdentity, HostScheduling,
    ProcessingLoadSummary, TimingEvidence,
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
}
const _: () = assert!(size_of::<CallbackLoad>() == 80 && size_of::<LoadSummary>() == 40);

fn observe(
    p: &ProductCapture, blocks: &[CallbackLoad], scheduling: HostScheduling,
) -> Option<ProcessingLoadSummary> {
    let pair = &p.spec.pair;
    let host = pair.pre.host;
    let capture = p.capture.as_ref()?;
    let pre = p.phase.span.as_ref()?;
    let (start, end) = pre.range();
    let window = capture.host_span()?;
    if capture.binding() != p.binding || capture.capture_id().get() != pair.take
        || pre.trial() != p.binding.trial() || !pre.matches_program(&p.table)
        || start.source != window.source || start.epoch != p.spec.preparation || start.clock_id != pair.clock
        || start.epoch != window.epoch || start.clock_id != window.clock_id
        || start.position < 0 || start.position < window.start || start.position >= end
        || pair.pre.process == 0 || pair.pre.process != pair.post.process
        || host.frames == 0 || host.frames != host.buffer || host.frames != pair.post.host.frames
        || host.buffer != pair.post.host.buffer || host.rate != pair.post.host.rate || host.rate != capture.sample_rate_hz()
    {
        return None;
    }
    // Prefix of the same real probe; the cap is only the fixed storage
    // limit for isolated comparison, not a product acceptance threshold.
    // Do not shrink this window to the set of callbacks that happened to arrive.
    let width = i64::from(host.frames);
    let count = end.checked_sub(start.position)?.checked_div(width)?.min(100);
    if count == 0 || usize::try_from(count).ok()? != blocks.len()
        || start.position.checked_add(count.checked_mul(width)?)? > window.end {
        return None;
    }
    let mut samples = Vec::with_capacity(blocks.len());
    let mut expected = Vec::with_capacity(blocks.len());
    for (i, b) in blocks.iter().enumerate() {
        let pos = start.position.checked_add(i64::try_from(i).ok()?.checked_mul(width)?)?;
        if b.expected != pos || b.pre_render != pos || b.post_render != pos || b.rate != host.rate
            || b.frames != host.frames || b.pre_project != b.post_project {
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
            block, thread_key, monotonic_ns, scheduling, timebase_key: u64::from(pair.pre.process),
        };
        expected.push(block);
        samples.push(measure_interval(edge(b.pre_thread, b.pre_ns), edge(b.post_thread, b.post_ns))?);
    }
    summarize_expected(&samples, &expected)
}

/// # Safety
/// Internal POST-only call after the RT ports have returned. The owner is
/// borrowed exclusively by the worker; views must be disjoint and valid.
/// Unknown scheduling yields no result; no fallback to display estimates.
#[no_mangle]
pub(super) unsafe extern "C" fn kirin_hypha_product_load_window(
    owner: *const KirinSignalTrialOwner, blocks: *const CallbackLoad,
    stride: u32, count: u32, schedule: u8, out: *mut LoadSummary, bytes: u32,
) -> bool {
    if stride as usize != size_of::<CallbackLoad>() || bytes as usize != size_of::<LoadSummary>()
        || !(1..=100).contains(&count) || blocks.is_null() || !blocks.is_aligned() || owner.is_null()
        || !owner.is_aligned() || out.is_null() || !out.is_aligned() {
        return false;
    }
    catch_unwind(AssertUnwindSafe(|| {
        let scheduling = match schedule {
            0 => HostScheduling::Unknown,
            1 => HostScheduling::RealtimeWithoutLookahead,
            2 => HostScheduling::LookaheadOrOffline,
            _ => return false,
        };
        let Some(p) = (unsafe { &*owner }).product.as_ref() else { return false };
        let records = unsafe { std::slice::from_raw_parts(blocks, count as usize) };
        let Some(s) = observe(p, records, scheduling) else { return false };
        unsafe {
            out.write(LoadSummary {
                median_ms: s.median_ms, p99_ms: s.p99_ms,
                median_percent: s.median_budget_percent, p99_percent: s.p99_budget_percent,
                observed: s.observations as u64,
            });
        }
        true
    })).unwrap_or(false)
}
