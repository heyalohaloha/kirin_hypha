//! Which passage of the audio a measured point belongs to. A LOOP visits the same project
//! position again and again, so an equal position alone never proves that PRE and POST measured
//! the same passage. Every observation therefore carries when its last sample arrived, on the one
//! clock all plug-in instances of this machine share, and how long its position run and its
//! measurement have been unbroken. Measure Thread and IO only; the Audio Thread writes none of it.
use serde::{Deserialize, Serialize};

const NS: u64 = 1_000_000_000;
/// PRE may be stamped this much after POST: two Measure Threads read their backlog at two moments.
const EARLY_NS: i128 = 150_000_000;
/// A host may render PRE this far ahead of POST and still be told from the next passage.
const AHEAD_NS: i128 = 1_000_000_000;
/// Without a known return, or a run long enough to exclude one, only this much is one passage.
const UNPROVEN_AHEAD_NS: i128 = 150_000_000;
/// The backlog and the clock are two reads. Preempted longer than this between them, read again.
const STEADY_NS: u64 = 5_000_000;

/// Monotonic, never stepped, and one clock for every process: each format loads its own copy.
#[cfg(unix)]
fn machine_now_ns() -> Option<u64> {
    #[cfg(target_os = "macos")]
    const CLOCK: libc::clockid_t = libc::CLOCK_UPTIME_RAW;
    #[cfg(not(target_os = "macos"))]
    const CLOCK: libc::clockid_t = libc::CLOCK_MONOTONIC;
    let mut now = libc::timespec {
        tv_sec: 0,
        tv_nsec: 0,
    };
    // SAFETY: `now` is a valid, writable timespec for the duration of the call.
    if unsafe { libc::clock_gettime(CLOCK, &mut now) } != 0 {
        return None;
    }
    let seconds = u64::try_from(now.tv_sec).ok()?;
    seconds
        .checked_mul(NS)?
        .checked_add(u64::try_from(now.tv_nsec).ok()?)
}

#[cfg(windows)]
fn machine_now_ns() -> Option<u64> {
    use windows_sys::Win32::System::Performance::{
        QueryPerformanceCounter, QueryPerformanceFrequency,
    };
    let (mut ticks, mut rate) = (0_i64, 0_i64);
    // SAFETY: both pointers are valid, writable i64 values for the duration of the calls.
    let read = unsafe {
        QueryPerformanceCounter(&mut ticks) != 0 && QueryPerformanceFrequency(&mut rate) != 0
    };
    if !read || rate <= 0 {
        return None;
    }
    let ns = u128::try_from(ticks).ok()? * u128::from(NS) / u128::try_from(rate).ok()?;
    u64::try_from(ns).ok()
}

/// When the first frame of an input span arrived, and its rate.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct HeardAt {
    pub ns: u64,
    pub rate: u32,
}

impl HeardAt {
    /// `waiting` answers how many frames, this span included, are accepted and not consumed yet.
    pub(crate) fn behind(waiting: impl Fn() -> Option<u64>, rate: u32) -> Option<Self> {
        Self::steady(machine_now_ns, waiting, rate)
    }

    fn steady(
        now: impl Fn() -> Option<u64>,
        waiting: impl Fn() -> Option<u64>,
        rate: u32,
    ) -> Option<Self> {
        for _ in 0..3 {
            let (before, waiting, after) = (now()?, waiting()?, now()?);
            if after.saturating_sub(before) <= STEADY_NS {
                return Self::before(after, waiting, rate);
            }
        }
        None
    }

    pub(crate) fn before(now_ns: u64, waiting: u64, rate: u32) -> Option<Self> {
        let ns = now_ns.checked_sub(frames_ns(waiting, rate)?)?;
        Some(Self { ns, rate })
    }

    pub(crate) fn after(self, frames: u64) -> Option<Self> {
        let ns = self.ns.checked_add(frames_ns(frames, self.rate)?)?;
        Some(Self { ns, ..self })
    }
}

fn frames_ns(frames: u64, rate: u32) -> Option<u64> {
    let rate = u128::from(rate);
    (rate != 0)
        .then(|| u128::from(frames) * u128::from(NS) / rate)
        .and_then(|ns| u64::try_from(ns).ok())
}

/// Internal PRE/POST exchange only, not Watch or an ABI. Absent from an older PRE.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize, Deserialize)]
pub struct PassFacts {
    /// When the endpoint's sample arrived, in ns of the machine-wide clock.
    pub at: u64,
    /// Unbroken frames of this position run: a jump, a pause or lost input starts it again.
    pub run: u64,
    /// Unbroken measured frames. Only a reset or lost input starts it again; a jump does not,
    /// because every absolute audio window continues across one.
    pub heard: u64,
    /// The shortest time, in frames, since this run's positions can have been heard before.
    /// 0: the position did not return where this run began.
    pub returned: u64,
}

/// One observation's facts, kept across position jumps until a measurement reset.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct PassPoint {
    pub observed: u64,
    pub facts: PassFacts,
}

impl PassFacts {
    /// Both points name the same position. True only when they are the same passage over it.
    pub(crate) fn same_passage(pre: Self, post: Self, rate: u32) -> bool {
        let ns = |frames: u64| frames_ns(frames, rate).map_or(0, i128::from);
        let ahead = i128::from(post.at) - i128::from(pre.at);
        let lap = [pre.returned, post.returned]
            .into_iter()
            .filter(|frames| *frames != 0)
            .min()
            .map(ns);
        if ahead < -EARLY_NS.min(lap.map_or(EARLY_NS, |lap| lap / 4)) {
            return false; // PRE already heard a later passage.
        }
        // POST has moved straight on since before PRE heard this position, so it passed it once.
        if ns(post.run) > ahead + EARLY_NS {
            return true;
        }
        ahead < lap.map_or(UNPROVEN_AHEAD_NS, |lap| AHEAD_NS.min(lap * 3 / 4))
    }
}

/// Since when PRE and POST have counted the same measured audio. A 3 s value may be subtracted
/// across a LOOP wrap or a seek both sides made, but not when one side reset or lost input.
#[derive(Clone, Copy, Debug, Default)]
pub(crate) struct CommonWindow {
    since: Option<(i128, u64)>,
}

impl CommonWindow {
    pub(crate) fn clear(&mut self) {
        self.since = None;
    }

    /// Call for every pair of the same passage, in order.
    pub(crate) fn observe(&mut self, pre_observed: u64, post_observed: u64, rate: u32) {
        let offset = i128::from(post_observed) - i128::from(pre_observed);
        let same = self.since.is_some_and(|(known, _)| {
            // Two hosts' callbacks may split the audio around a wrap by a few samples.
            (known - offset).abs() <= i128::from(rate / 1_000)
        });
        if !same {
            let step = (u64::from(rate) + 5) / 10;
            self.since = Some((offset, post_observed.saturating_sub(step)));
        }
    }

    pub(crate) fn covers(
        &self,
        pre: PassFacts,
        post: PassFacts,
        post_observed: u64,
        frames: u64,
    ) -> bool {
        pre.heard >= frames
            && post.heard >= frames
            && self
                .since
                .is_some_and(|(_, since)| post_observed.saturating_sub(since) >= frames)
    }
}

#[cfg(test)]
#[path = "pass_facts_tests.rs"]
mod tests;
