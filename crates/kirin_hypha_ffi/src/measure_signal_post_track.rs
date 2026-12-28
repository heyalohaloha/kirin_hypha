//! One POST's own count of one interval. One serial callback, atomics only.
use super::guard::{Stage, Word, SECOND};
use super::Block;
use std::cmp::Ordering::Less;
use std::sync::atomic::{AtomicU32, AtomicU64, Ordering::Relaxed};

/// Turns frames into time and carries the rest, also over a new rate. Always
/// rounded so that the end comes later, never earlier.
#[derive(Default)]
struct Clock {
    carry: AtomicU32,
    rate: AtomicU32,
}
impl Clock {
    fn restart(&self) {
        self.carry.store(0, Relaxed);
    }
    fn add(&self, block: &Block) -> u64 {
        let rate = u64::from(known(block.rate));
        let before = u64::from(self.rate.swap(rate as u32, Relaxed));
        let mut carry = u64::from(self.carry.load(Relaxed));
        if before != 0 && before != rate {
            carry = carry * rate / before;
        }
        let total = u64::from(block.frames) * SECOND + carry;
        self.carry.store((total % rate) as u32, Relaxed);
        total / rate
    }
}
/// An unknown rate counts as the highest one: the output returns later than
/// asked for, but it returns.
fn known(rate: u32) -> u32 {
    if rate == 0 {
        384_000
    } else {
        rate
    }
}
/// A length the command gave in frames.
pub(super) fn time(frames: u32, rate: u32) -> u64 {
    match rate {
        0 if frames != 0 => 5 * SECOND, // the longest protection there is
        0 => 0,
        rate => (u64::from(frames) * SECOND).div_ceil(u64::from(rate)),
    }
}

/// What is left of a time. That of a measured delay ends with a quiet second,
/// except while the DAW plays its own material; during a newer take the input
/// says nothing.
#[derive(Default)]
pub(super) struct Rest {
    left: AtomicU64,
    clock: Clock,
}
impl Rest {
    pub(super) fn start(&self, left: u64) {
        self.left.store(left, Relaxed);
        self.clock.restart();
    }
    pub(super) fn left(&self) -> u64 {
        self.left.load(Relaxed)
    }
    pub(super) fn count(&self, block: &Block) {
        let left = self.left().saturating_sub(self.clock.add(block));
        self.left.store(left, Relaxed);
    }
    /// Anything but a quiet input asks for a whole quiet second from here on,
    /// also an input that is no number.
    fn hear(&self, block: &Block, quiet: f32) {
        let heard = !matches!(block.peak.partial_cmp(&quiet), Some(Less));
        if heard && !block.playing && !block.muted && self.left() < SECOND {
            self.start(SECOND);
        }
    }
}

#[derive(Default)]
pub(super) struct Track {
    /// The word this count began with.
    seen: AtomicU64,
    rest: Rest,
}
impl Track {
    /// Whether a complete count of this word lets the output pass. Asked at the
    /// start of the next block, before anything of it is heard, and final: an
    /// interval that moves on after this look is over for this output.
    pub(super) fn complete(&self, word: Word) -> bool {
        matches!(word.stage(), Stage::Play | Stage::Tail)
            && self.seen.load(Relaxed) == word.bits()
            && self.rest.left() == 0
    }
    /// One block muted by an interval that is not over; `quiet` is the limit in
    /// this chain. The block in which a stage is first seen is not counted: the
    /// stage may be news of this very block. What it brings is heard all the
    /// same. The one that completes the time is muted to its end.
    pub(super) fn count(&self, word: Word, block: &Block, quiet: f32) {
        let news = self.seen.swap(word.bits(), Relaxed) != word.bits();
        if news {
            self.rest.start(word.left());
        }
        match word.stage() {
            Stage::Play if block.playing && !news => self.rest.count(block),
            Stage::Tail => {
                if !news {
                    self.rest.count(block);
                }
                self.rest.hear(block, quiet);
            }
            _ => {}
        }
    }
}
