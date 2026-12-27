//! Watch worker half of the optional v2 sidecar (`<owner>.vu2.json`, 49 points).
//! The non-RT worker writes it only beside its own current v1 file, only from a
//! completed 16384/32768-frame callback with exactly 49 measured checkpoints, and
//! only with a separate host presentation observation. In every other state it
//! removes the v2 file it wrote. The v1 file, its bytes and its lifetime are not
//! touched here.
use super::{Block, HostPresentation, LargeWatchBinding, Notice, Scope, Sender, POINTS, SUFFIX};
use crate::watch_link::{request::Target, WatchMetadata};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicI32, AtomicU64, Ordering::SeqCst};

const MAX_PROOF_MS: u64 = 75;

// Translate an existing observation conservatively. An integer millisecond packet
// must not make a timestamp younger (75 ms + 1 ns is too old for the 75 ms proof).
fn to_observed_epoch_ms(mono_ns: u64, observed_ns: u64, wall_ms: u64) -> Option<u64> {
    let age_ms = mono_ns.checked_sub(observed_ns)?.div_ceil(1_000_000);
    wall_ms.checked_sub(age_ms).filter(|ms| *ms != 0)
}

/// One completed large callback: 49 measured needle states at whole-frame offsets
/// (`[offset, Lpos×10⁴, Rpos×10⁴, Lvelocity×100, Rvelocity×100]`, the first at 0)
/// and the separately measured state at `first_frame + frames`.
#[derive(Clone)]
pub struct LiveVuCheckpoints {
    /// Increments on every playback discontinuity, seek, format or channel change.
    pub generation: u64,
    /// Callback ingress on the clock bound by `bind_live_vu_clock`.
    pub callback_ns: u64,
    pub first_frame: u64,
    pub frames: u32,
    pub rate: u32,
    pub channels: u8,
    pub points: [[i32; 5]; POINTS],
    pub end: [i32; 4],
}

impl WatchMetadata {
    /// Audio callback only, before the v1 publication of the same callback. `None`
    /// states that this callback has no complete 49-point block (small buffer, stop,
    /// invalid input). Fixed-size atomic stores only: no allocation, lock, wait or I/O.
    pub fn publish_live_vu_checkpoints(&self, block: Option<&LiveVuCheckpoints>) {
        self.fast_vu.large.publish(block);
    }

    /// An independent host presentation source only: the absolute frame that the host
    /// reports as presented at `observed_ns` (the clock bound by `bind_live_vu_clock`).
    /// Never derive it from a processBlock frame assignment, callback count, scheduled
    /// or predicted audio time, file time or wall time. Carry the original render
    /// generation and callback stamp from the observation's own block correlation;
    /// do not attach the observation to whichever callback happens to be newest.
    pub fn observe_live_vu_presentation(
        &self,
        generation: u64,
        render_callback_ns: u64,
        observed_ns: u64,
        presented_frame: u64,
    ) {
        self.fast_vu
            .large
            .observe(generation, render_callback_ns, observed_ns, presented_frame);
    }
}

/// Single checkpoint producer and a separate presentation producer, each with its
/// own sequence word. The worker reads each once per tick and never spins.
pub(in crate::watch_link) struct LargeSlot {
    seq: AtomicU64,
    generation: AtomicU64,
    callback_ns: AtomicU64,
    first: AtomicU64,
    frames: AtomicU64,
    rate: AtomicU64,
    channels: AtomicU64,
    points: [[AtomicI32; 5]; POINTS],
    end: [AtomicI32; 4],
    shown_seq: AtomicU64,
    shown_generation: AtomicU64,
    shown_callback_ns: AtomicU64,
    shown_ns: AtomicU64,
    shown_frame: AtomicU64,
}

impl Default for LargeSlot {
    fn default() -> Self {
        let word = || AtomicU64::new(0);
        Self {
            seq: word(),
            generation: word(),
            callback_ns: word(),
            first: word(),
            frames: word(),
            rate: word(),
            channels: word(),
            points: std::array::from_fn(|_| std::array::from_fn(|_| AtomicI32::new(0))),
            end: std::array::from_fn(|_| AtomicI32::new(0)),
            shown_seq: word(),
            shown_generation: word(),
            shown_callback_ns: word(),
            shown_ns: word(),
            shown_frame: word(),
        }
    }
}

enum Read {
    Busy,
    Empty,
    Block(u64, Box<LiveVuCheckpoints>),
}

impl LargeSlot {
    /// Callbacks long enough for 49 points arrive here.
    pub(in crate::watch_link) fn in_use(&self) -> bool {
        self.frames.load(SeqCst) != 0
    }

    fn publish(&self, block: Option<&LiveVuCheckpoints>) {
        self.seq.fetch_add(1, SeqCst);
        if let Some(b) = block {
            self.generation.store(b.generation, SeqCst);
            self.callback_ns.store(b.callback_ns, SeqCst);
            self.first.store(b.first_frame, SeqCst);
            self.rate.store(u64::from(b.rate), SeqCst);
            self.channels.store(u64::from(b.channels), SeqCst);
            for (fields, row) in self.points.iter().zip(&b.points) {
                for (field, value) in fields.iter().zip(row) {
                    field.store(*value, SeqCst);
                }
            }
            for (field, value) in self.end.iter().zip(&b.end) {
                field.store(*value, SeqCst);
            }
        }
        self.frames
            .store(block.map_or(0, |b| u64::from(b.frames)), SeqCst);
        self.seq.fetch_add(1, SeqCst);
    }

    fn observe(&self, generation: u64, callback_ns: u64, observed_ns: u64, presented_frame: u64) {
        self.shown_seq.fetch_add(1, SeqCst);
        self.shown_generation.store(generation, SeqCst);
        self.shown_callback_ns.store(callback_ns, SeqCst);
        self.shown_ns.store(observed_ns, SeqCst);
        self.shown_frame.store(presented_frame, SeqCst);
        self.shown_seq.fetch_add(1, SeqCst);
    }

    /// The callback id is this slot's publication number: it increases with every
    /// callback and never repeats inside one process.
    fn block(&self) -> Read {
        let seq = self.seq.load(SeqCst);
        if seq == 0 {
            return Read::Empty;
        }
        if seq & 1 != 0 {
            return Read::Busy;
        }
        let narrow = |word: &AtomicU64| u32::try_from(word.load(SeqCst)).ok();
        let (Some(frames), Some(rate), Some(channels)) = (
            narrow(&self.frames),
            narrow(&self.rate),
            narrow(&self.channels).and_then(|c| u8::try_from(c).ok()),
        ) else {
            return Read::Empty;
        };
        let block = LiveVuCheckpoints {
            generation: self.generation.load(SeqCst),
            callback_ns: self.callback_ns.load(SeqCst),
            first_frame: self.first.load(SeqCst),
            frames,
            rate,
            channels,
            points: std::array::from_fn(|i| {
                std::array::from_fn(|k| self.points[i][k].load(SeqCst))
            }),
            end: std::array::from_fn(|k| self.end[k].load(SeqCst)),
        };
        if self.seq.load(SeqCst) != seq {
            Read::Busy
        } else if frames == 0 {
            Read::Empty
        } else {
            Read::Block(seq / 2, Box::new(block))
        }
    }

    fn presented_for(&self, generation: u64, callback_ns: u64) -> Option<(u64, u64)> {
        let seq = self.shown_seq.load(SeqCst);
        if seq == 0 || seq & 1 != 0 {
            return None;
        }
        let source_generation = self.shown_generation.load(SeqCst);
        let source_callback = self.shown_callback_ns.load(SeqCst);
        let observed = (self.shown_ns.load(SeqCst), self.shown_frame.load(SeqCst));
        (self.shown_seq.load(SeqCst) == seq
            && generation != 0
            && callback_ns != 0
            && source_generation == generation
            && source_callback == callback_ns
            && observed.0 >= source_callback)
            .then_some(observed)
    }
}

/// Exact Watch scope facts of the admitted writer (never a JSON-supplied role).
#[derive(Clone, Debug, PartialEq, Eq)]
pub(in crate::watch_link) struct V2Scope {
    host_pid: u32,
    session: String,
    post: bool,
}

impl V2Scope {
    /// From the same legacy Watch JSON the admitted writer just saved for `watch`.
    pub(in crate::watch_link) fn from_watch(
        legacy: &str,
        watch: &Path,
        owner: &str,
        post: bool,
    ) -> Option<Self> {
        let target = serde_json::from_str::<Target>(legacy).ok()?;
        let instance = watch.parent()?.file_name()?.to_str()?;
        (target.valid()
            && !target.daw_session_id.is_empty()
            && target.watch_owner_id == owner
            && target.instance_id == instance
            && target.host_process_id == crate::current_host_process_id())
        .then_some(Self {
            host_pid: target.host_process_id,
            session: target.daw_session_id,
            post,
        })
    }
}

/// The worker's current v1 route for this tick.
pub(in crate::watch_link) struct V2Route<'a> {
    pub(in crate::watch_link) marker: &'a Path,
    pub(in crate::watch_link) owner: uuid::Uuid,
    pub(in crate::watch_link) facts: &'a V2Scope,
}

impl V2Route<'_> {
    fn resolve(&self) -> Option<(PathBuf, Scope, PathBuf)> {
        let instance = self.marker.parent()?.parent()?;
        let scope = Scope {
            host_pid: self.facts.host_pid,
            raw_daw_session: self.facts.session.clone(),
            instance: instance.file_name()?.to_str()?.to_owned(),
            post: self.facts.post,
            owner: self.owner.hyphenated().to_string(),
        };
        let root = instance.parent()?.to_path_buf();
        Some((root, scope, self.marker.with_extension(SUFFIX)))
    }
}

/// Owned by the Watch worker. Dropping it removes the v2 file it wrote.
#[derive(Default)]
pub(in crate::watch_link) struct V2Writer {
    sender: Sender,
    written: Option<PathBuf>,
    proof_ms: u64,
    admitted: Option<(u64, u64)>,
}

impl V2Writer {
    /// One worker tick. `route` is `None` unless the worker's own v1 file for the
    /// current route exists after this tick; `current` is the same route, permission,
    /// format, channel and live-lease fence that guards the v1 rename. `newest_ns` is
    /// the callback ingress of the newest v1 sample, `mono_ns` the bound clock now and
    /// `clock_ms` the local wall clock in Unix ms.
    pub(in crate::watch_link) fn sync(
        &mut self,
        route: Option<V2Route<'_>>,
        slot: &LargeSlot,
        mono_ns: u64,
        newest_ns: u64,
        clock_ms: impl Fn() -> u64,
        current: impl Fn() -> bool,
    ) {
        let Some(route) = route else {
            return self.withdraw();
        };
        // Atomics first: without a 49-point producer this costs no file or lease work.
        let (id, raw) = match slot.block() {
            Read::Busy => return self.expire(clock_ms()),
            Read::Empty => return self.withdraw(),
            Read::Block(id, raw) => (id, raw),
        };
        let Some((root, scope, path)) = route.resolve() else {
            return self.withdraw();
        };
        if self.written.as_ref().is_some_and(|old| *old != path)
            || self
                .sender
                .bound_scope
                .as_ref()
                .is_some_and(|old| *old != scope)
        {
            // A different owner, instance, session, role or file is a new route.
            self.withdraw();
            self.sender = Sender::default();
            self.admitted = None;
        }
        if !current() {
            return self.withdraw();
        }
        let wall_ms = clock_ms();
        // A newer v1 callback without its own 49-point block means the block is not
        // the latest audio (for example after a switch to a small buffer).
        if !matches!(raw.frames, 16384 | 32768) || raw.callback_ns < newest_ns {
            return self.withdraw();
        }
        let to_ms = |ns| to_observed_epoch_ms(mono_ns, ns, wall_ms);
        // The original callback stamp of one callback never changes afterwards.
        let callback_ms = match self.admitted {
            Some((old, ms)) if old == id => ms,
            _ => {
                let Some(ms) = to_ms(raw.callback_ns) else {
                    return self.withdraw();
                };
                self.admitted = Some((id, ms));
                ms
            }
        };
        let block = Block {
            generation: raw.generation,
            callback_id: id,
            callback_ms,
            first: raw.first_frame,
            frames: raw.frames,
            rate: raw.rate,
            channels: raw.channels,
            points: raw.points,
            end: raw.end,
        };
        // A seek or format change retires the displayed packet immediately.
        // Merely seeing the new render generation is not presentation evidence.
        if self
            .sender
            .history
            .as_ref()
            .is_some_and(|(old, _, _)| block.generation > old.generation)
        {
            self.withdraw();
        }
        let proof = slot
            .presented_for(raw.generation, raw.callback_ns)
            .and_then(|(ns, frame)| Some((to_ms(ns)?, frame)));
        if let Some((observed_ms, presented_frame)) = proof {
            let witness = HostPresentation {
                scope: &scope,
                generation: block.generation,
                callback_id: block.callback_id,
                observed_ms,
                presented_frame,
            };
            // Kirin OS 1.8.0 probes this exact file itself and older readers never open it.
            // Only a ready packet with real proof is written; no waiting packet can hide v1.
            let binding = LargeWatchBinding {
                scope: &scope,
                callback_frames: block.frames,
                reader_ready_for_large_route: true,
            };
            let notice = Notice::Present {
                block: &block,
                witness: &witness,
            };
            if self
                .sender
                .publish_at_watch_worker(&root, route.marker, binding, &clock_ms, notice, &current)
                .unwrap_or(false)
            {
                self.written = Some(path);
                self.proof_ms = observed_ms;
            }
        }
        self.expire(wall_ms);
    }

    // No current proof for the written packet: remove it instead of leaving old data.
    fn expire(&mut self, wall_ms: u64) {
        if self.written.is_some() && wall_ms.saturating_sub(self.proof_ms) > MAX_PROOF_MS {
            self.withdraw();
        }
    }

    /// Remove only the file this writer wrote. Its sequence stays monotonic per scope.
    pub(in crate::watch_link) fn withdraw(&mut self) {
        if let Some(path) = self.written.take() {
            let _ = std::fs::remove_file(path);
        }
    }
}

impl Drop for V2Writer {
    fn drop(&mut self) {
        self.withdraw();
    }
}

#[cfg(test)]
#[path = "fast_vu_v2_feed_tests.rs"]
mod tests;

// The two clock candidates consume the writer's completed checkpoint snapshot
// only in an isolated experiment. Neither can supply a publishable witness.
#[cfg(test)]
#[path = "fast_vu_v2_clock_candidate_tests.rs"]
mod clock_candidate_tests;
