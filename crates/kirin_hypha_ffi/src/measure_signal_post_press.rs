//! What the message thread asks of the POST hold: the press, and what to show.
use super::guard::{Stage, Word};
use super::{KirinPostHold, Ordering, HELD, SLOTS, STOPPED};

impl KirinPostHold {
    /// What mutes this output, also through this POST's own command.
    fn mutes(&self) -> impl Iterator<Item = (usize, Word)> + '_ {
        (0..SLOTS).filter_map(|i| self.muted_by(i).map(|word| (i, word)))
    }

    /// What the user can mean by a press made now. Asked before anything else
    /// is done about that press: a take that begins later is not meant, also
    /// not one that begins while this looks around.
    pub fn note_seen(&self) {
        self.note_until(self.guard.begun());
    }
    pub(super) fn note_until(&self, until: u64) {
        for (i, noted) in self.noted.iter().enumerate() {
            let seen = self
                .muted_by(i)
                .filter(|_| self.guard.slot(i).begun_by(until));
            noted.store(seen.map_or(0, Word::serial), Ordering::Relaxed);
        }
    }

    /// The user's one press for everything noted. This POST waits for none of
    /// it any more: its next block passes, and its command ends there too. The
    /// intervals are opened at once, so it also holds if this POST is gone
    /// before its next block. Another POST that still measures keeps its own
    /// interval, also after PRE has stopped and between two takes: there the
    /// press returns this output alone.
    pub fn press(&self) -> bool {
        let mut any = false;
        for (i, noted) in self.noted.iter().enumerate() {
            let serial = noted.swap(0, Ordering::Relaxed);
            if serial == 0 {
                continue;
            }
            any = true;
            let own = self.current.load(Ordering::Acquire) == serial;
            let slot = self.guard.slot(i);
            if own || slot.for_all(serial) {
                slot.open(serial);
            }
            self.stop_waiting(i, serial);
        }
        any
    }

    /// 0, or `HELD` while anything mutes this POST; with `STOPPED` only if 4 s
    /// of playing end every one of them.
    pub fn inherited(&self) -> u32 {
        let mut marks = 0;
        for (_, word) in self.mutes() {
            if word.stage() != Stage::Play {
                return HELD;
            }
            marks = HELD | STOPPED;
        }
        marks
    }

    /// No publication is left for this endpoint: no next take will follow.
    pub fn end_bridge(&self) {
        self.bridge_over.store(true, Ordering::Release);
        if !self.in_take.load(Ordering::Acquire) {
            self.take_over();
        }
    }

    pub fn holding(&self) -> bool {
        self.mutes().next().is_some()
    }
}
