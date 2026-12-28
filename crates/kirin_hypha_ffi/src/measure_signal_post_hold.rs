//! POST output that stays muted after a take's command has released.
//!
//! A repeat ends its recording early so the next take can start; the speakers
//! still wait the full protection time. One per POST endpoint, outliving every
//! trial, so it also covers the callbacks between two takes. What is known of
//! an interval is in the process-wide `guard`; how much of its time has passed
//! is counted by every POST for itself, in `track`. RT calls touch atomics only.
use kirin_measure::measure_probe_chain_noise::{ChainNoise, QUIET_PEAK};
use std::sync::atomic::{AtomicBool, AtomicU64, AtomicUsize, Ordering};
use std::sync::{Arc, LazyLock};
#[path = "measure_signal_post_guard.rs"]
mod guard;
#[path = "measure_signal_post_press.rs"]
mod press;
#[path = "measure_signal_post_track.rs"]
mod track;
use guard::{Guard, Output, Stage, Word, FOUR_SECONDS, SLOTS};
use track::Track;

/// Time after which an awaited next take is not coming any more, on the clock:
/// also while the host processes nothing here.
const NEXT_TAKE_NS: u64 = 30_000_000_000;

/// Bits of the release word and of the endpoint render result.
const BRIDGE: u32 = 8;
/// The command mutes without its own delay: a POST that replaces this one must
/// wait for the user's press, or for the DAW playing again.
pub(super) const HELD: u32 = 16;
// POST-local release word: evidence of this command's PRE being stopped.
pub(super) const STOPPED: u32 = 32;
/// The command has ended its own mute. Without this bit nothing is released:
/// a command that only stops calling leaves its interval as it is.
pub(super) const DONE: u32 = 64;
const FRAMES_SHIFT: u32 = 8;
const MAX_FRAMES: i64 = (1 << 24) - 1;

pub(super) fn release_word(frames: i64, continues: bool) -> u32 {
    let frames = u32::try_from(frames.clamp(0, MAX_FRAMES)).unwrap_or(0);
    DONE | (frames << FRAMES_SHIFT) | if continues { BRIDGE } else { 0 }
}

/// The one guard of this process. Tests run side by side: there it is one per
/// thread, shared by the product's reservations and the holds they are for.
#[cfg(not(test))]
fn process() -> Arc<Guard> {
    static PROCESS: LazyLock<Arc<Guard>> = LazyLock::new(Arc::default);
    Arc::clone(&PROCESS)
}
#[cfg(test)]
fn process() -> Arc<Guard> {
    thread_local!(static PROCESS: LazyLock<Arc<Guard>> = LazyLock::new(Arc::default));
    PROCESS.with(|guard| Arc::clone(guard))
}

/// What one callback does with the endpoint's output.
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum Verdict {
    Pass,
    /// Clear it although no command mutes it.
    Clear,
    /// Pass, rising from zero: this POST may have replaced a muted one, or one
    /// whose output was still coming back.
    Rise,
}

/// One callback's plain facts.
#[derive(Clone, Copy)]
pub(super) struct Block {
    pub(super) now_ns: u64,
    pub(super) playing: bool,
    /// 0 while the host's rate is unknown.
    pub(super) rate: u32,
    pub(super) frames: u32,
    /// Of the original input; not a number if there was none to read.
    pub(super) peak: f32,
    /// The endpoint has not yet raised an earlier return to the full level.
    pub(super) rising: bool,
    /// A command cleared this block.
    pub(super) muted: bool,
    /// That command's release word.
    pub(super) release: u32,
    /// The published user action and run, 0 while none is.
    pub(super) action: u64,
    pub(super) take: u64,
}

pub struct KirinPostHold {
    guard: Arc<Guard>,
    /// The intervals this output waits for, and whether it is back in full.
    /// Made off RT when the endpoint is created, before any callback.
    output: Arc<Output>,
    /// Its own count of each.
    tracks: [Track; SLOTS],
    /// The last take that muted this output: its interval, its slot, its run,
    /// and whether it still does.
    current: AtomicU64,
    place: AtomicUsize,
    take: AtomicU64,
    in_take: AtomicBool,
    /// After its end the next take of this action is awaited here, and the
    /// output does not return in between. No other POST knows or cares.
    bridging: AtomicBool,
    bridge_action: AtomicU64,
    bridge_over: AtomicBool,
    bridge_since: AtomicU64,
    /// Message thread: what the user saw when pressing; never a later one.
    noted: [AtomicU64; SLOTS],
    /// Its very first block rises from zero, unless something mutes it: it may
    /// have replaced a POST that was not back in full. Known at its creation, or
    /// when it stops waiting for a take that was only about to mute then, and
    /// has done so before this output had any block.
    rise: AtomicBool,
    fresh: AtomicBool,
    noise: ChainNoise,
    /// When it is destroyed. Unknown counts as an output that never returned.
    gone_ns: u64,
}

impl Default for KirinPostHold {
    fn default() -> Self {
        Self::with_guard(process(), 0)
    }
}
impl Drop for KirinPostHold {
    /// Its command mutes no more, and says nothing about the end either.
    fn drop(&mut self) {
        self.take_over();
        self.guard.leave(&self.output, self.gone_ns);
    }
}

impl KirinPostHold {
    fn with_guard(guard: Arc<Guard>, now_ns: u64) -> Self {
        let (output, replaces) = guard.join(now_ns);
        Self {
            guard,
            output,
            tracks: std::array::from_fn(|_| Track::default()),
            current: AtomicU64::default(),
            place: AtomicUsize::default(),
            take: AtomicU64::default(),
            in_take: AtomicBool::default(),
            bridging: AtomicBool::default(),
            bridge_action: AtomicU64::default(),
            bridge_over: AtomicBool::default(),
            bridge_since: AtomicU64::default(),
            noted: std::array::from_fn(|_| AtomicU64::default()),
            rise: AtomicBool::new(replaces),
            fresh: AtomicBool::new(true),
            noise: ChainNoise::default(),
            gone_ns: u64::MAX,
        }
    }
    /// Off RT, after its last callback.
    fn gone_at(mut self, now_ns: u64) {
        self.gone_ns = now_ns;
    }

    /// The word of an interval that mutes this output now.
    fn muted_by(&self, i: usize) -> Option<Word> {
        let serial = self.output.waits[i].load(Ordering::Acquire);
        let word = (serial != 0).then(|| self.guard.slot(i).word())?;
        (word.shut() && word.serial() == serial).then_some(word)
    }
    fn stop_waiting(&self, i: usize, serial: u64) {
        if self.fresh.load(Ordering::Relaxed) && self.guard.slot(i).has_begun(serial) {
            self.rise.store(true, Ordering::Release);
        }
        let _ =
            self.output.waits[i].compare_exchange(serial, 0, Ordering::AcqRel, Ordering::Relaxed);
    }

    /// Below this the input is quiet for this chain.
    fn quiet_peak(&self) -> f32 {
        self.noise.quiet_peak().unwrap_or(QUIET_PEAK)
    }
    /// While nothing is measured or held here and the DAW is stopped, the input
    /// is the chain's own noise.
    fn learn_noise(&self, block: &Block) {
        if block.playing || block.muted || self.holding() {
            self.noise.pause();
        } else {
            self.noise.observe(block.peak, block.frames, block.rate);
        }
    }

    /// At the start of a block, before anything of it is heard: what is over
    /// for this output by now. True if that ends the command of this run: it
    /// has no clock and no press of its own. An empty block has no output: there
    /// nothing ends, and only what a press has ended before is told.
    pub(super) fn starts_block(&self, block: &Block) -> bool {
        if block.frames != 0 {
            // First whether a next take is still awaited: then what was waited
            // out meanwhile is over before this block brings anything new.
            self.await_next_take(block);
            self.let_go();
        }
        let ends = block.take != 0
            && self.in_take.load(Ordering::Relaxed)
            && self.take.load(Ordering::Relaxed) == block.take
            && self.current.load(Ordering::Relaxed) != 0
            && !self.waits_for_own();
        if ends {
            self.take_over();
        }
        ends
    }
    fn let_go(&self) {
        for i in 0..SLOTS {
            let serial = self.output.waits[i].load(Ordering::Acquire);
            if serial == 0 {
                continue;
            }
            let word = self.guard.slot(i).word();
            let awaits = self.bridging.load(Ordering::Relaxed)
                && self.current.load(Ordering::Relaxed) == serial;
            if word.serial() != serial
                || word.stage() == Stage::Open
                || !awaits && self.tracks[i].complete(word)
            {
                self.stop_waiting(i, serial);
            }
        }
    }
    fn waits_for_own(&self) -> bool {
        let serial = self.current.load(Ordering::Relaxed);
        let place = self.place.load(Ordering::Relaxed);
        serial != 0 && self.output.waits[place].load(Ordering::Acquire) == serial
    }

    /// The rest of the same block, once its command has spoken. An empty block
    /// has no output and changes nothing.
    pub(super) fn observe(&self, block: &Block) -> Verdict {
        if block.frames == 0 {
            return Verdict::Pass;
        }
        self.learn_noise(block);
        // Also without a command to ask for it before the block.
        self.starts_block(block);
        let missed =
            self.fresh.swap(false, Ordering::Relaxed) && self.output.missed.load(Ordering::Acquire);
        let running =
            self.in_take.load(Ordering::Relaxed) && self.take.load(Ordering::Relaxed) == block.take;
        if block.muted && !running {
            self.begin(block);
        }
        self.hear_command(block);
        let known = self.quiet_peak();
        let (mut dim, mut shut) = (false, false);
        for i in 0..SLOTS {
            if self.muted_by(i).is_none() {
                continue;
            }
            // Everybody can see this output muted before it is: also a POST that
            // is created while a press opens this interval.
            if !dim {
                self.output.dims(block.now_ns);
                dim = true;
            }
            if let Some(word) = self.muted_by(i) {
                let quiet = known.max(self.guard.slot(i).quiet());
                self.tracks[i].count(word, block, quiet);
                shut = true;
            }
        }
        // Later than this, the output itself knows what it was.
        let first = self.rise.swap(false, Ordering::Relaxed) || missed;
        let in_full = !(block.muted || shut || first || block.rising);
        self.output.heard(in_full, block.now_ns);
        match (block.muted, shut) {
            (false, true) => Verdict::Clear,
            (false, false) if first => Verdict::Rise,
            _ => Verdict::Pass,
        }
    }

    /// What this POST knows of its last interval, for everybody, while it
    /// still waits for it itself.
    fn advance(&self, stage: Stage, left: u64) {
        if self.waits_for_own() {
            let serial = self.current.load(Ordering::Relaxed);
            let place = self.place.load(Ordering::Relaxed);
            self.guard.slot(place).advance(serial, stage, left);
        }
    }

    /// The measurement that muted this output is over: a press of any POST may
    /// open its last interval for everybody from here on.
    fn take_over(&self) {
        let serial = self.current.load(Ordering::Relaxed);
        let place = self.place.load(Ordering::Relaxed);
        if serial != 0 {
            self.guard.slot(place).take_over(serial);
        }
    }

    /// A take mutes this output for the first time. The measurement of the one
    /// before is over with that, if its command never said so.
    fn begin(&self, block: &Block) {
        let take = block.take;
        // Reserved before this take was published: see `Reservation`. Without
        // one, a callback was entered twice; what is known so far stays.
        let Some((place, serial)) = self.guard.reserved(take) else {
            return;
        };
        self.take_over();
        self.bridging.store(false, Ordering::Relaxed);
        self.bridge_over.store(false, Ordering::Release);
        self.take.store(take, Ordering::Relaxed);
        self.in_take.store(true, Ordering::Relaxed);
        self.place.store(place, Ordering::Relaxed);
        // This POST's own before anybody can see it mute: a press that means it
        // then opens it for everybody, also between these two lines.
        self.current.store(serial, Ordering::Release);
        let quiet = self.quiet_peak();
        let slot = (place, serial);
        if !self.guard.begin(slot, &self.output, quiet, block.now_ns) {
            self.current.store(0, Ordering::Release);
            self.in_take.store(false, Ordering::Relaxed);
        }
    }

    fn hear_command(&self, block: &Block) {
        if !self.in_take.load(Ordering::Relaxed) {
            return;
        }
        if block.release & STOPPED != 0 {
            self.advance(Stage::Play, FOUR_SECONDS);
        }
        if block.release & DONE == 0 {
            return;
        }
        self.in_take.store(false, Ordering::Relaxed);
        let left = track::time(block.release >> FRAMES_SHIFT, block.rate);
        self.advance(Stage::Tail, left);
        let follows = block.release & BRIDGE != 0;
        if !follows || self.bridge_over.load(Ordering::Acquire) {
            self.take_over();
        }
        if follows {
            self.bridge_since.store(block.now_ns, Ordering::Relaxed);
            self.bridge_action.store(block.action, Ordering::Relaxed);
            self.bridging.store(true, Ordering::Relaxed);
        }
    }

    /// Between two takes of one action the interval runs on, but this output
    /// stays muted. None follows once the DAW plays: a take needs it stopped.
    fn await_next_take(&self, block: &Block) {
        if !self.bridging.load(Ordering::Relaxed) {
            return;
        }
        // The clock runs on while the host gives this output no blocks.
        let since = self.bridge_since.load(Ordering::Relaxed);
        let late = block.now_ns.saturating_sub(since) >= NEXT_TAKE_NS;
        let other = block.action != 0 && block.action != self.bridge_action.load(Ordering::Relaxed);
        if self.bridge_over.swap(false, Ordering::AcqRel) || other || late || block.playing {
            self.bridging.store(false, Ordering::Relaxed);
            self.take_over();
        }
    }

    /// The first POST of a process of its own.
    #[cfg(test)]
    pub(super) fn alone() -> Self {
        Self::with_guard(Arc::default(), 0)
    }
    #[cfg(test)]
    pub(super) fn successor_at(&self, now_ns: u64) -> Self {
        Self::with_guard(Arc::clone(&self.guard), now_ns)
    }
    #[cfg(test)]
    pub(super) fn successor(&self) -> Self {
        self.successor_at(0)
    }
    #[cfg(test)]
    pub(super) fn reserve(&self, take: u64) -> bool {
        self.guard.reserve(take).is_some()
    }
    /// The registry's evidence that PRE of this run is silent for good.
    #[cfg(test)]
    pub(super) fn prove(&self, take: u64) -> bool {
        self.guard.prove(take)
    }
    #[cfg(test)]
    pub(super) fn press_now(&self) {
        self.note_seen();
        self.press();
    }
    /// One whole callback of a fixture: a take that nobody has reserved is
    /// reserved when it first mutes.
    #[cfg(test)]
    pub(super) fn callback(&self, block: &Block) -> Verdict {
        if block.muted
            && block.frames != 0
            && !(self.in_take.load(Ordering::Relaxed)
                && self.take.load(Ordering::Relaxed) == block.take)
            && self.guard.reserved(block.take).is_none()
        {
            self.guard.reserve(block.take);
        }
        self.observe(block)
    }
    /// Pure fixtures: the run is named by its action; `DONE` separates takes.
    #[allow(clippy::too_many_arguments)] // one callback's plain facts
    #[cfg(test)]
    pub fn block(
        &self,
        now_ns: u64,
        playing: bool,
        rate: u32,
        frames: u32,
        quiet: bool,
        muted: bool,
        release: u32,
        action: u64,
    ) -> bool {
        self.callback(&Block {
            now_ns,
            playing,
            rate,
            frames,
            peak: if quiet { 0.0 } else { 1.0 },
            rising: false,
            muted,
            release,
            action,
            take: action,
        }) == Verdict::Clear
    }
}

/// The slot of one take, held by whoever owns that take. A take that ends
/// before its POST has muted anything gives it back.
pub(super) struct Reservation {
    guard: Arc<Guard>,
    place: usize,
    serial: u64,
}
impl Reservation {
    /// Off RT, before the take is published. None: it must not start.
    pub(super) fn of(take: u64) -> Option<Self> {
        let guard = process();
        let (place, serial) = guard.reserve(take)?;
        Some(Self {
            guard,
            place,
            serial,
        })
    }
    /// Every POST created from now on knows that this take mutes: before that,
    /// PRE must not sound.
    pub(super) fn begun(&self) -> bool {
        let word = self.guard.slot(self.place).word();
        word.serial() == self.serial && word.shut()
    }
}
impl Drop for Reservation {
    fn drop(&mut self) {
        self.guard.give_back(self.place, self.serial);
        // Its POST says itself when it stops waiting for the next take.
        let slot = self.guard.slot(self.place);
        if slot.word().stage() != Stage::Tail {
            slot.take_over(self.serial);
        }
    }
}

include!("measure_signal_post_hold_ffi.rs");

#[cfg(test)]
#[path = "measure_signal_post_hold_tests.rs"]
mod tests;

#[cfg(test)]
#[path = "measure_signal_post_hold_creation_tests.rs"]
mod creation_tests;

#[cfg(test)]
#[path = "measure_signal_post_guard_tests.rs"]
mod guard_tests;
