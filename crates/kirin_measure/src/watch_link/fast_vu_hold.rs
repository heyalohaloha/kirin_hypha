//! A lap with no new needle value: remove the v1 file, or leave it a little longer.
//!
//! A moment's lateness (the newest sample is 75 ms old, the route was not looked at for
//! 250 ms, or the read met the audio writer) is not a closed meter. The last file stays,
//! untouched, until its own sample is 300 ms old. Everything else removes it at once.
use super::{written_belongs_to_binding, LiveVu, Route};
use std::{
    path::{Path, PathBuf},
    sync::atomic::Ordering::SeqCst,
    time::{Duration, Instant},
};

pub(super) const HOLD_LIMIT: Duration = Duration::from_millis(300);

/// Why the file was removed.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(super) enum Gone {
    NoBinding,
    /// Another path or a newer binding.
    Rebound,
    /// Stop, silence, bypass, offline, BLIND, audition, another worker, or closed.
    Forbidden,
    FormatOrChannels,
    NoClock,
    /// The read failed for none of the three late reasons.
    Unreadable,
    Lease,
    /// Late for 300 ms.
    Expired,
}

impl Gone {
    pub(super) fn name(self) -> &'static str {
        match self {
            Self::NoBinding => "no_binding",
            Self::Rebound => "rebound",
            Self::Forbidden => "forbidden",
            Self::FormatOrChannels => "format_or_channels",
            Self::NoClock => "no_clock",
            Self::Unreadable => "unreadable",
            Self::Lease => "lease",
            Self::Expired => "expired",
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub(super) enum Settled {
    /// There was no file.
    Nothing,
    /// This lap has a value for the file's path.
    Current,
    /// Left as it is. `overlapped`: only the audio writer was in the way and the sample
    /// is still young, which keeps the fast lap and the 49-point file as before.
    Held {
        age: Duration,
        overlapped: bool,
    },
    Removed(Gone),
}

impl Settled {
    /// Counts as a live sample: the fast lap and the 49-point file beside v1.
    pub(super) fn keep(self) -> bool {
        matches!(
            self,
            Self::Held {
                overlapped: true,
                ..
            }
        )
    }
}

/// What the worker knows about its file and this lap.
pub(super) struct Lap<'a> {
    pub(super) vu: &'a LiveVu,
    pub(super) binding: Option<&'a Route>,
    pub(super) format_scope: u64,
    /// Sequence of the audio tap before this lap read it.
    pub(super) before: u64,
    pub(super) now: Instant,
    /// Sample time and channel count of the written file.
    pub(super) source_ns: u64,
    pub(super) channels: usize,
}

impl Lap<'_> {
    /// `next` is the path this lap has a new value for. `lease` is asked last: it opens a file.
    pub(super) fn settle(
        &self,
        written: &mut Option<(PathBuf, u64, u64)>,
        next: Option<&Path>,
        allowed: impl Fn() -> bool,
        lease: impl Fn(&Route) -> bool,
    ) -> Settled {
        let Some((path, format, seq)) = written.as_ref() else {
            return Settled::Nothing;
        };
        let judged = match next {
            Some(next) if next == path => return Settled::Current,
            Some(_) => Err(Gone::Rebound),
            None => self.judge(path, *format, *seq, allowed, lease),
        };
        match judged {
            Ok(held) => held,
            Err(why) => {
                let _ = std::fs::remove_file(path);
                *written = None;
                Settled::Removed(why)
            }
        }
    }

    fn judge(
        &self,
        path: &Path,
        format: u64,
        seq: u64,
        allowed: impl Fn() -> bool,
        lease: impl Fn(&Route) -> bool,
    ) -> Result<Settled, Gone> {
        let route = self.binding.ok_or(Gone::NoBinding)?;
        if route.path != path || !written_belongs_to_binding(seq, route.after_seq) {
            return Err(Gone::Rebound);
        }
        if !allowed() {
            return Err(Gone::Forbidden);
        }
        if route.format != format
            || format != self.format_scope
            || self.vu.channels.load(SeqCst) != self.channels as u64
        {
            return Err(Gone::FormatOrChannels);
        }
        let age = self.vu.age_of(self.source_ns).ok_or(Gone::NoClock)?;
        let newest = self.vu.ns.load(SeqCst);
        self.vu.age_of(newest).ok_or(Gone::NoClock)?;
        let stale_sample = self.vu.sample_age(newest).is_none();
        let stale_route = !route.fresh(self.now);
        // Looked at last: a publication after the age above shows here.
        let overlap = self.before & 1 != 0 || self.vu.seq.load(SeqCst) != self.before;
        if !(stale_sample || stale_route || overlap) {
            return Err(Gone::Unreadable);
        }
        if age >= HOLD_LIMIT {
            return Err(Gone::Expired);
        }
        if !lease(route) {
            return Err(Gone::Lease);
        }
        Ok(Settled::Held {
            age,
            overlapped: overlap && !stale_route && self.vu.sample_age(self.source_ns).is_some(),
        })
    }
}

/// The running hold, for the optional QA trace.
#[derive(Default)]
pub(super) struct Hold {
    laps: u32,
    longest: Duration,
}

impl Hold {
    /// Returns a finished hold to record: how it ended, laps kept, oldest sample shown.
    /// A removal is returned even when nothing was held.
    pub(super) fn note(&mut self, settled: Settled) -> Option<(&'static str, u32, Duration)> {
        let end = match settled {
            Settled::Held { age, .. } => {
                self.laps = self.laps.saturating_add(1);
                self.longest = self.longest.max(age);
                return None;
            }
            Settled::Removed(why) => why.name(),
            Settled::Current if self.laps != 0 => "resumed",
            Settled::Current | Settled::Nothing => return None,
        };
        let ended = std::mem::take(self);
        Some((end, ended.laps, ended.longest))
    }

    /// The worker ends with its file still there.
    pub(super) fn close(&mut self) -> (&'static str, u32, Duration) {
        let ended = std::mem::take(self);
        ("worker_end", ended.laps, ended.longest)
    }
}

#[cfg(test)]
#[path = "fast_vu_hold_tests.rs"]
mod tests;
