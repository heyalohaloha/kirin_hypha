//! Optional Watch v2 sender contract. The Watch worker drives it through `feed`; a
//! packet exists only while a 49-point large callback and a host presentation are supplied.
use serde_json::json;
use std::path::{Path, PathBuf};
#[path = "fast_vu_v2_feed.rs"]
mod feed;
pub use feed::LiveVuCheckpoints;
pub(super) use feed::{LargeSlot, V2Route, V2Scope, V2Writer};
const SUFFIX: &str = "vu2.json";
// Additive POST observation contract. Never put a version 3 object at the
// legacy v1 or the independent large-buffer v2 destination.
pub(super) const POST_OBSERVATION_VERSION: u8 = 3;
const MAX: u64 = (1 << 53) - 1;
const POINTS: usize = 49;
type Needle = [i32; 4];
type Point = [i32; 5];

#[derive(Debug, Clone, PartialEq, Eq)]
struct Scope {
    host_pid: u32,
    raw_daw_session: String,
    instance: String,
    post: bool,
    owner: String,
}

impl Scope {
    fn exact(&self) -> bool {
        let id = |s: &str| {
            !s.is_empty()
                && s.len() <= 80
                && s.bytes()
                    .all(|b| b.is_ascii_alphanumeric() || matches!(b, b'-' | b'_'))
        };
        self.host_pid != 0
            && id(&self.raw_daw_session)
            && id(&self.instance)
            && self.owner.len() == 36
            && self.owner.bytes().enumerate().all(|(i, b)| {
                if [8, 13, 18, 23].contains(&i) {
                    b == b'-'
                } else {
                    b.is_ascii_digit() || (b'a'..=b'f').contains(&b)
                }
            })
            && self.owner.bytes().any(|b| b != b'-' && b != b'0')
    }
}

#[derive(Clone, PartialEq, Eq)]
struct Block {
    generation: u64,
    callback_id: u64,
    callback_ms: u64,
    first: u64,
    frames: u32,
    rate: u32,
    channels: u8,
    points: [Point; POINTS],
    end: Needle,
}

// Rust callers that can obtain this must source it independently. Never turn a processBlock
// frame assignment, callback count, interrupt/jitter estimate or wall time into this receipt.
struct HostPresentation<'a> {
    scope: &'a Scope,
    generation: u64,
    callback_id: u64,
    observed_ms: u64,
    presented_frame: u64,
}
// The production worker withdraws by removal; waiting packets stay contract-tested.
#[cfg_attr(not(test), allow(dead_code))]
#[derive(Clone, Copy)]
enum Waiting {
    Stopped,
    Seek,
    Format,
    Authority,
    ClockUnavailable,
}
impl Waiting {
    fn label(self) -> &'static str {
        match self {
            Self::Stopped => "stopped",
            Self::Seek => "seek",
            Self::Format => "format",
            Self::Authority => "authority",
            Self::ClockUnavailable => "clock-unavailable",
        }
    }
}

enum Notice<'a> {
    #[cfg_attr(not(test), allow(dead_code))]
    Wait { generation: u64, reason: Waiting },
    // A complete real block and independent proof must arrive from separate producers.
    Present {
        block: &'a Block,
        witness: &'a HostPresentation<'a>,
    },
}

#[derive(Default)]
struct Sender {
    seq: u64,
    generation: u64,
    history: Option<(Block, u64, u64)>,
    bound_scope: Option<Scope>,
}
fn bounded(x: u64) -> bool {
    x > 0 && x <= MAX
}
fn age(now: u64, old: u64, limit: u64) -> bool {
    bounded(now) && bounded(old) && now.checked_sub(old).is_some_and(|age| age <= limit)
}
fn safe_value(needle: Needle, channels: u8) -> bool {
    (0..=640_000).contains(&needle[0])
        && (0..=640_000).contains(&needle[1])
        && needle[2].unsigned_abs() <= 100_000_000
        && needle[3].unsigned_abs() <= 100_000_000
        && (channels == 2 || (needle[1] == 0 && needle[3] == 0))
}
impl Block {
    fn valid(&self) -> bool {
        if !matches!(self.rate, 44100 | 48000 | 96000)
            || !matches!(self.frames, 16384 | 32768)
            || !matches!(self.channels, 1 | 2)
            || self
                .first
                .checked_add(u64::from(self.frames))
                .is_none_or(|end| end > MAX)
            || !bounded(self.callback_id)
            || !bounded(self.callback_ms)
            || !bounded(self.generation)
            || !safe_value(self.end, self.channels)
        {
            return false;
        }
        let mut previous = -1;
        for [at, l, r, dl, dr] in self.points {
            if at <= previous
                || at >= self.frames as i32
                || (previous < 0 && at != 0)
                || !safe_value([l, r, dl, dr], self.channels)
            {
                return false;
            }
            previous = at;
        }
        true
    }
}

impl Sender {
    fn candidate(&self, scope: &Scope, now: u64, notice: Notice<'_>) -> Option<(Vec<u8>, Self)> {
        if !scope.exact()
            || !bounded(now)
            || self.bound_scope.as_ref().is_some_and(|old| old != scope)
        {
            return None;
        }
        let seq = self.seq.checked_add(1).filter(|x| bounded(*x))?;
        let (generation, state, facts, history) = match notice {
            Notice::Wait { generation, reason } => {
                // A stopped/seek/format/authority fence cannot be undone by another
                // packet for the previous generation, even if its seq is later.
                if !bounded(generation)
                    || generation < self.generation
                    || (generation == self.generation && self.history.is_some())
                {
                    return None;
                }
                (
                    generation,
                    "waiting",
                    json!({"observed_at_ms":now,"reason":reason.label()}),
                    None,
                )
            }
            Notice::Present { block, witness } => {
                if !block.valid()
                    || witness.scope != scope
                    || witness.generation != block.generation
                    || witness.callback_id != block.callback_id
                    || !age(now, witness.observed_ms, 75)
                    || witness.observed_ms < block.callback_ms
                    || block.generation < self.generation
                    || witness.presented_frame < block.first
                    || witness.presented_frame > block.first + u64::from(block.frames)
                {
                    return None;
                }
                let (same_block, previous) = self
                    .history
                    .as_ref()
                    .filter(|(old, _, _)| old.generation == block.generation)
                    .map_or((false, None), |(old, stamp, frame)| {
                        (
                            old.callback_id == block.callback_id,
                            Some((old, *stamp, *frame)),
                        )
                    });
                if !same_block && !age(now, block.callback_ms, 100) {
                    return None;
                }
                if let Some((old, stamp, frame)) = previous {
                    if block.callback_id < old.callback_id
                        || witness.observed_ms <= stamp
                        || witness.presented_frame <= frame
                        || (same_block && old != block)
                        || (!same_block
                            && (block.callback_ms <= old.callback_ms
                                || block.first < old.first + u64::from(old.frames)
                                || block.rate != old.rate
                                || block.channels != old.channels))
                    {
                        return None;
                    }
                } else if block.generation == self.generation && self.seq != 0 {
                    // A previous waiting fence is terminal for that generation.
                    return None;
                }
                let data = json!({
                    "rate":block.rate, "channels":block.channels, "callback":[block.callback_id,block.callback_ms,block.first,u64::from(block.frames)],
                    "progress":["host-presentation",witness.observed_ms,witness.presented_frame],
                    "points":block.points.as_slice(),"end":block.end
                });
                (
                    block.generation,
                    "ready",
                    data,
                    Some((block.clone(), witness.observed_ms, witness.presented_frame)),
                )
            }
        };
        let mut value = json!({
            "v":2,"kind":"watch-vu-checkpoints","owner":scope.owner,"scope":[scope.host_pid,scope.raw_daw_session,scope.instance, if scope.post {"POST"} else {"PRE"}],
            "seq":seq,"generation":generation,"state":state
        });
        value.as_object_mut()?.extend(facts.as_object()?.clone());
        let bytes = serde_json::to_vec(&value).ok()?;
        (bytes.len() <= 4096).then(|| {
            (
                bytes,
                Self {
                    seq,
                    generation,
                    history,
                    bound_scope: Some(scope.clone()),
                },
            )
        })
    }

    // Approved owner file, non-RT only. The caller supplies the already-admitted lease
    // marker and gets its route/lease/format/proof guard rechecked at atomic rename.
    fn publish(
        &mut self,
        root: &Path,
        marker: &Path,
        scope: &Scope,
        clock: impl Fn() -> u64,
        notice: Notice<'_>,
        current: impl Fn() -> bool,
    ) -> std::io::Result<bool> {
        let Some(path) = destination(root, marker, scope) else {
            return Ok(false);
        };
        if !current() {
            return Ok(false);
        }
        let start = clock();
        let (proof_ms, new_callback_ms) = match &notice {
            Notice::Wait { .. } => (start, None),
            Notice::Present { block, witness } => {
                let retained = self.history.as_ref().is_some_and(|(old, _, _)| {
                    old.generation == block.generation && old.callback_id == block.callback_id
                });
                (
                    witness.observed_ms,
                    (!retained).then_some(block.callback_ms),
                )
            }
        };
        let Some((bytes, next)) = self.candidate(scope, start, notice) else {
            return Ok(false);
        };
        crate::atomic_file::write_bytes_atomic_if(&path, &bytes, || {
            let commit = clock();
            current()
                && commit >= start
                && age(commit, proof_ms, 75)
                && new_callback_ms.is_none_or(|original| age(commit, original, 100))
                && destination(root, marker, scope).as_ref() == Some(&path)
        })?;
        *self = next;
        Ok(true)
    }
}

fn destination(root: &Path, marker: &Path, scope: &Scope) -> Option<PathBuf> {
    let dir = marker.parent()?;
    if !scope.exact()
        || marker.file_name()?.to_str()? != format!("{}.lease", scope.owner)
        || dir.file_name()?.to_str()? != ".watch_owners"
        || dir.parent()?.file_name()?.to_str()? != scope.instance
        || !root.is_absolute()
        || !dir.starts_with(root)
        || dir == root
        || std::fs::symlink_metadata(root)
            .map_or(true, |m| !m.is_dir() || m.file_type().is_symlink())
        || dir.ancestors().take_while(|p| *p != root).any(|p| {
            std::fs::symlink_metadata(p).map_or(true, |m| !m.is_dir() || m.file_type().is_symlink())
        })
        || std::fs::symlink_metadata(marker).map_or(true, |meta| {
            !meta.is_file() || meta.file_type().is_symlink()
        })
    {
        return None;
    }
    let path = marker.with_extension(SUFFIX);
    match std::fs::symlink_metadata(&path) {
        Ok(meta) if meta.is_file() && !meta.file_type().is_symlink() => Some(path),
        Err(err) if err.kind() == std::io::ErrorKind::NotFound => Some(path),
        _ => None,
    }
}
// Non-RT seam. A caller must positively establish that THIS Watch owner/route
// has a large-buffer v2 reader. Older or small-buffer routes get no .vu2 file.
struct LargeWatchBinding<'a> {
    scope: &'a Scope,
    callback_frames: u32,
    reader_ready_for_large_route: bool,
}
impl Sender {
    fn publish_at_watch_worker(
        &mut self,
        root: &Path,
        marker: &Path,
        route: LargeWatchBinding<'_>,
        clock: impl Fn() -> u64,
        notice: Notice<'_>,
        current: impl Fn() -> bool,
    ) -> std::io::Result<bool> {
        if !route.reader_ready_for_large_route
            || !matches!(route.callback_frames, 16384 | 32768)
            || matches!(&notice, Notice::Present { block, .. } if block.frames != route.callback_frames)
        {
            return Ok(false);
        }
        self.publish(root, marker, route.scope, clock, notice, current)
    }
}

#[cfg(test)]
#[path = "fast_vu_v2_contract_tests.rs"]
mod tests;
