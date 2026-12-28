//! One protection interval per take, shared by every POST of this process.
//!
//! Shared is only what is known about an interval, never how much of its time
//! has passed: each POST that waits for it counts that by itself (`track`), and
//! at the end lets only itself pass. Nobody opens an interval for another POST,
//! except the user's press. The stage only goes up, in one word with its
//! serial, so whoever loses an exchange has lost it to a later stage.
//!
//! Which intervals a POST waits for is settled when it is created, and by its
//! own takes: a list per POST, which only that POST empties. An interval is
//! waited out when its own POST and all others that waited for it have done so.
//! If one of them is gone before that, its path may still hold the sound, and
//! nobody else can tell: every later POST waits, too, until the user's press.
//!
//! Slots are given out and lists are made off the audio thread under one lock;
//! RT calls touch atomics only.
use std::sync::atomic::{
    fence, AtomicBool, AtomicU32, AtomicU64,
    Ordering::{AcqRel, Acquire, Relaxed, Release, SeqCst},
};
use std::sync::{Arc, Mutex, MutexGuard, PoisonError, Weak};

/// Takes that are prepared or still protect an output. The registry prepares at
/// most 64 at once, so 64 are always left for those that protect one. If all
/// are taken, the next take is not allowed to start.
pub(super) const SLOTS: usize = 128;
/// Time is counted in this unit: every usual sample rate divides it, so a
/// sample is a whole number of units and nothing is ever rounded.
pub(super) const SECOND: u64 = 56_448_000;
pub(super) const FOUR_SECONDS: u64 = 4 * SECOND;
const LEFT_BITS: u32 = 29;
const STAGE_BITS: u32 = 3;
const LEFT_MAX: u64 = (1 << LEFT_BITS) - 1;
/// A POST created this soon after an output was back in full may replace the
/// one whose output was still coming back.
const LATELY_NS: u64 = 10_000_000_000;
/// An output that is not back in full, for as long as it is not.
const DIM: u64 = u64::MAX;

/// In the order in which an interval goes through them; none is ever undone.
#[derive(Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Debug)]
pub(super) enum Stage {
    /// Given to a take that has not muted anything yet. Mutes nobody.
    Reserved,
    /// It has muted, and PRE is not proven stopped: only a press opens it.
    Running,
    /// PRE is proven stopped: over after 4 s of the DAW playing.
    Play,
    /// A proven end: the rest of the measured delay, the last second quiet.
    Tail,
    /// Never used, given back, or opened by a press.
    Open,
}
const STAGES: [Stage; 5] = [
    Stage::Reserved,
    Stage::Running,
    Stage::Play,
    Stage::Tail,
    Stage::Open,
];

#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub(super) struct Word(u64);
impl Word {
    fn new(serial: u64, stage: Stage, left: u64) -> Self {
        // An empty slot is 0, the same as an open one.
        let stage = (stage as u64 + 1) % STAGES.len() as u64;
        Self(serial << (LEFT_BITS + STAGE_BITS) | stage << LEFT_BITS | left.min(LEFT_MAX))
    }
    pub(super) fn serial(self) -> u64 {
        self.0 >> (LEFT_BITS + STAGE_BITS)
    }
    /// What a POST has to count from the moment it sees this word.
    pub(super) fn left(self) -> u64 {
        self.0 & LEFT_MAX
    }
    pub(super) fn stage(self) -> Stage {
        let code = (self.0 >> LEFT_BITS & ((1 << STAGE_BITS) - 1)) as usize;
        STAGES[(code + STAGES.len() - 1) % STAGES.len()]
    }
    pub(super) fn bits(self) -> u64 {
        self.0
    }
    /// Mutes whoever waits for it.
    pub(super) fn shut(self) -> bool {
        !matches!(self.stage(), Stage::Reserved | Stage::Open)
    }
}

/// One interval.
#[derive(Default)]
pub(super) struct Slot {
    word: AtomicU64,
    /// The one published run this interval protects; names it for the proof.
    take: AtomicU64,
    /// The how manieth to begin; 0 until all about its begin is written. No
    /// press can mean it before that, so the slot stays with this take so long.
    begun: AtomicU64,
    /// Its serial until its measurement is over. That outlasts PRE, as what PRE
    /// has sent is still on its way into the recording, and it goes on between
    /// two takes of one action.
    under_way: AtomicU64,
    /// A POST that waited for it is gone, and had not waited it out.
    owed: AtomicBool,
    /// What its own POST knew as quiet here, for others that wait for it.
    quiet: AtomicU32,
}
impl Slot {
    pub(super) fn word(&self) -> Word {
        Word(self.word.load(Acquire))
    }
    pub(super) fn quiet(&self) -> f32 {
        f32::from_bits(self.quiet.load(Acquire))
    }
    /// This interval has reached `stage`, unless it is already that far. True
    /// if it was this call that brought it there.
    pub(super) fn advance(&self, serial: u64, stage: Stage, left: u64) -> bool {
        for _ in 0..STAGES.len() {
            let word = self.word();
            if serial == 0 || word.serial() != serial || word.stage() >= stage {
                return false;
            }
            let next = Word::new(serial, stage, left);
            #[cfg(test)]
            now(&WHEN_MOVES);
            if self
                .word
                .compare_exchange(word.0, next.0, AcqRel, Relaxed)
                .is_ok()
            {
                return true;
            }
        }
        false
    }
    /// Its own POST measures no more: its command has ended and no other take is
    /// awaited, or it is gone, or the owner of the take is.
    pub(super) fn take_over(&self, serial: u64) {
        let _ = self.under_way.compare_exchange(serial, 0, AcqRel, Relaxed);
    }
    /// Whether the press of any POST may open it for everybody: not while its
    /// own POST still measures, although PRE may be proven stopped by then.
    pub(super) fn for_all(&self, serial: u64) -> bool {
        let word = self.word();
        word.serial() == serial && word.shut() && self.under_way.load(Acquire) != serial
    }
    /// The user's press: over for everybody, at whatever stage it is by now.
    pub(super) fn open(&self, serial: u64) {
        self.advance(serial, Stage::Open, 0);
    }
    /// Whether exactly this interval has muted anything.
    pub(super) fn has_begun(&self, serial: u64) -> bool {
        let begun = self.begun.load(Acquire) != 0;
        begun && self.word().serial() == serial
    }
    /// Whether it was already one of the first `until` that have begun.
    pub(super) fn begun_by(&self, until: u64) -> bool {
        (1..=until).contains(&self.begun.load(Acquire))
    }
}

/// What the others may know of one POST. Written by its own audio thread, and
/// by its message thread for a press.
pub(super) struct Output {
    /// The intervals it waits for: a serial per slot, or 0.
    pub(super) waits: [AtomicU64; SLOTS],
    /// One of these has begun, is over, and its slot is another one's by now.
    pub(super) missed: AtomicBool,
    /// `DIM` from its first muted block until it is back in full, then when
    /// that was. 0: never muted.
    dim: AtomicU64,
}
impl Output {
    /// One block with sound in it, or the silence instead of it.
    pub(super) fn heard(&self, in_full: bool, now_ns: u64) {
        if (self.dim.load(Relaxed) == DIM) == in_full {
            let dim = if in_full {
                now_ns.clamp(1, DIM - 1)
            } else {
                DIM
            };
            self.dim.store(dim, Release);
        }
    }
    /// This output is about to be muted by an interval that may be opened at
    /// this very moment. Look at the interval again after this: either it is
    /// open by then, or a POST that sees it open sees this output dim.
    pub(super) fn dims(&self, now_ns: u64) {
        self.heard(false, now_ns);
        fence(SeqCst);
        #[cfg(test)]
        now(&WHEN_DIM);
    }
}
fn lately(dim: u64, now_ns: u64) -> bool {
    dim == DIM || dim != 0 && now_ns.saturating_sub(dim) <= LATELY_NS
}

// What a test does from another thread in one exact moment.
#[cfg(test)]
type Moment = std::cell::RefCell<Option<Box<dyn FnOnce()>>>;
#[cfg(test)]
thread_local! {
    /// An interval is about to reach its next stage, and has not yet.
    pub(super) static WHEN_MOVES: Moment = const { std::cell::RefCell::new(None) };
    /// A take can be seen running, and has no number yet.
    pub(super) static WHEN_RUNNING: Moment = const { std::cell::RefCell::new(None) };
    /// Its number is out, and its POST has not finished that block.
    pub(super) static WHEN_BEGUN: Moment = const { std::cell::RefCell::new(None) };
    /// An output says that it is about to be muted.
    pub(super) static WHEN_DIM: Moment = const { std::cell::RefCell::new(None) };
}
#[cfg(test)]
fn now(moment: &'static std::thread::LocalKey<Moment>) {
    if let Some(act) = moment.take() {
        act();
    }
}

/// Off RT only: who gets a slot, and who waits for one.
#[derive(Default)]
struct Outputs {
    alive: Vec<Weak<Output>>,
    /// The latest `dim` of those that are gone.
    gone_dim: u64,
}

pub(super) struct Guard {
    outputs: Mutex<Outputs>,
    seq: AtomicU64,
    /// How many intervals have begun.
    begun: AtomicU64,
    slots: [Slot; SLOTS],
}

impl Default for Guard {
    fn default() -> Self {
        Self {
            outputs: Mutex::default(),
            seq: AtomicU64::default(),
            begun: AtomicU64::default(),
            slots: std::array::from_fn(|_| Slot::default()),
        }
    }
}
impl Guard {
    pub(super) fn slot(&self, i: usize) -> &Slot {
        &self.slots[i]
    }
    /// How many have begun: every one that begins from now on has a higher number.
    pub(super) fn begun(&self) -> u64 {
        self.begun.load(Acquire)
    }
    fn outputs(&self) -> MutexGuard<'_, Outputs> {
        let mut outputs = self.outputs.lock().unwrap_or_else(PoisonError::into_inner);
        outputs.alive.retain(|output| output.strong_count() != 0);
        outputs
    }
    fn find(&self, take: u64, stage: impl Fn(Stage) -> bool) -> Option<(usize, u64)> {
        (0..SLOTS).find_map(|i| {
            // The run is read between two looks at one serial, so it is its own.
            let word = self.slots[i].word();
            (take != 0
                && stage(word.stage())
                && self.slots[i].take.load(Acquire) == take
                && self.slots[i].word().serial() == word.serial())
            .then_some((i, word.serial()))
        })
    }

    /// Off RT, under the lock: whether a POST that is created now has to wait
    /// for this interval. Not once everybody has waited it out: then nothing
    /// of that take is on its way.
    fn unfinished(&self, i: usize, alive: &[Weak<Output>]) -> Option<Word> {
        let slot = &self.slots[i];
        let word = slot.word();
        // Its own POST waits before it can be seen running, and stops only at
        // the end. The word alone says whether it has begun: `begun` may still
        // come from a block that was cut off by a return of the slot.
        let waited_out = word.stage() != Stage::Reserved
            && !slot.owed.load(Acquire)
            && !alive
                .iter()
                .filter_map(Weak::upgrade)
                .any(|output| output.waits[i].load(Acquire) == word.serial());
        (word.stage() != Stage::Open && !waited_out).then_some(word)
    }

    /// Off RT: a new POST waits for every interval that is not over by now,
    /// also for one whose take is only about to mute. The second value: it may
    /// replace a POST whose output was not back in full. A take that has muted
    /// nothing yet is no reason for that.
    pub(super) fn join(&self, now_ns: u64) -> (Arc<Output>, bool) {
        let mut outputs = self.outputs();
        let mut muting = false;
        let waits: [AtomicU64; SLOTS] = std::array::from_fn(|i| {
            let word = self.unfinished(i, &outputs.alive);
            muting |= word.is_some_and(Word::shut);
            AtomicU64::new(word.map_or(0, Word::serial))
        });
        // Read after the lists: whoever has stopped waiting there is dim here,
        // and so is whoever was just being muted by what is open by now.
        fence(SeqCst);
        let replaces = muting
            || lately(outputs.gone_dim, now_ns)
            || outputs
                .alive
                .iter()
                .filter_map(Weak::upgrade)
                .any(|output| lately(output.dim.load(Acquire), now_ns));
        let output = Arc::new(Output {
            waits,
            missed: AtomicBool::default(),
            dim: AtomicU64::new(if replaces { DIM } else { 0 }),
        });
        outputs.alive.push(Arc::downgrade(&output));
        (output, replaces)
    }
    /// Off RT, after its last callback: this POST is gone. What it still waited
    /// for, nobody has waited out in its place.
    pub(super) fn leave(&self, output: &Output, now_ns: u64) {
        let mut outputs = self.outputs();
        for (slot, wait) in self.slots.iter().zip(&output.waits) {
            // Before the take has begun, nothing of it is in any path.
            let serial = wait.swap(0, AcqRel);
            let word = slot.word();
            if serial != 0 && word.serial() == serial && word.shut() {
                slot.owed.store(true, Release);
            }
        }
        let dim = output.dim.swap(0, AcqRel);
        outputs.gone_dim = outputs.gone_dim.max(if dim == DIM { now_ns } else { dim });
    }

    /// Off RT, before the take is published: its slot and serial. None: every
    /// slot is taken, so this take must not start.
    pub(super) fn reserve(&self, take: u64) -> Option<(usize, u64)> {
        let outputs = self.outputs();
        let place =
            (0..SLOTS).find(|&i| take != 0 && self.unfinished(i, &outputs.alive).is_none())?;
        // Nothing refers to this slot any more, so its old word is final.
        let slot = &self.slots[place];
        let old = slot.word().serial();
        for output in outputs.alive.iter().filter_map(Weak::upgrade) {
            if slot.has_begun(old) && output.waits[place].load(Acquire) == old {
                output.missed.store(true, Release);
            }
        }
        let serial = self.seq.fetch_add(1, AcqRel) + 1;
        slot.word
            .store(Word::new(serial, Stage::Open, 0).0, Release);
        slot.take.store(take, Release);
        slot.begun.store(0, Release);
        slot.under_way.store(serial, Release);
        slot.owed.store(false, Release);
        slot.quiet.store(0, Relaxed);
        slot.word
            .store(Word::new(serial, Stage::Reserved, 0).0, Release);
        Some((place, serial))
    }
    /// Off RT: a take that ended before its POST muted anything. Harmless for
    /// one that has begun, and when asked again.
    pub(super) fn give_back(&self, place: usize, serial: u64) {
        let reserved = Word::new(serial, Stage::Reserved, 0);
        let open = Word::new(serial, Stage::Open, 0);
        let _ = self.slots[place]
            .word
            .compare_exchange(reserved.0, open.0, AcqRel, Relaxed);
    }

    /// The place of a take that has not muted anything yet.
    pub(super) fn reserved(&self, take: u64) -> Option<(usize, u64)> {
        self.find(take, |stage| stage == Stage::Reserved)
    }

    /// The first muted block of the take reserved there, on its POST's audio
    /// thread. Everybody who can see it running can also see that this POST
    /// waits for it, and that its output is dim. False: the take was given back
    /// meanwhile, and the slot is no longer its own.
    pub(super) fn begin(
        &self,
        (place, serial): (usize, u64),
        own: &Output,
        quiet: f32,
        now_ns: u64,
    ) -> bool {
        let slot = &self.slots[place];
        own.heard(false, now_ns);
        own.waits[place].store(serial, Release);
        if !slot.advance(serial, Stage::Running, 0) {
            own.waits[place].store(0, Release);
            return false;
        }
        #[cfg(test)]
        now(&WHEN_RUNNING);
        slot.quiet.store(quiet.to_bits(), Release);
        // The number is drawn after everybody can see it running: a press that
        // counts it in was made later than that.
        slot.begun
            .store(self.begun.fetch_add(1, AcqRel) + 1, Release);
        #[cfg(test)]
        now(&WHEN_BEGUN);
        true
    }

    /// PRE of exactly this run is silent for good. The caller has its stopped
    /// receipt, or has revoked it and fenced its callback. Asking again is
    /// harmless; every interval of this run learns it, and no other one.
    pub(super) fn prove(&self, take: u64) -> bool {
        let mut known = false;
        for slot in &self.slots {
            let word = slot.word();
            // The run is read between two looks at one serial, so it is its own.
            if take != 0 && word.shut() && slot.take.load(Acquire) == take {
                slot.advance(word.serial(), Stage::Play, FOUR_SECONDS);
                known |= slot.word().serial() == word.serial();
            }
        }
        known
    }
}
