// The findings of the first sound-safety audit, each as the order of events that
// opened the output early, or never. All run the production hold and guard.
use super::{guard::SECOND, track::Rest, *};

const RATE: u32 = 48_000;
const N: u32 = 480;
const MS: u64 = 1_000_000;

struct Post {
    hold: KirinPostHold,
    now_ns: u64,
}
impl Drop for Post {
    fn drop(&mut self) {
        self.hold.gone_ns = self.now_ns;
    }
}
impl Post {
    fn new(hold: KirinPostHold, now_ns: u64) -> Self {
        Self { hold, now_ns }
    }
    /// A later-created POST of the same process, called from this time on.
    fn next(&self) -> Self {
        Self::new(self.hold.successor_at(self.now_ns), self.now_ns)
    }
    fn at(&mut self, change: impl FnOnce(&mut Block)) -> Verdict {
        let mut block = facts(self.now_ns);
        change(&mut block);
        self.now_ns += u64::from(block.frames) * 1_000_000_000 / u64::from(block.rate.max(1));
        self.hold.callback(&block)
    }
    /// Its command clears one block of `take`.
    fn command(&mut self, action: u64, take: u64, release: u32) {
        let verdict = self.at(|b| {
            (b.muted, b.action, b.take, b.release) = (true, action, take, release);
        });
        assert_eq!(verdict, Verdict::Pass);
    }
    fn play(&mut self) -> Verdict {
        self.at(|b| b.playing = true)
    }
    fn press(&self) {
        self.hold.press_now();
    }
    /// The start of a stopped block while `take` is published.
    fn starts(&self, take: u64) -> bool {
        let block = facts(self.now_ns);
        self.hold.starts_block(&Block { take, ..block })
    }
    /// The owner of a take that never began drops its reservation.
    fn give_back(&self, take: u64) {
        let guard = &self.hold.guard;
        let (place, serial) = guard.reserved(take).unwrap();
        guard.give_back(place, serial);
    }
    /// Blocks of playing until the output passes, at most `limit`.
    fn plays_until_open(&mut self, limit: u32) -> Option<u32> {
        (0..limit).find(|_| self.play() != Verdict::Clear)
    }
}
fn owner() -> Post {
    Post::new(KirinPostHold::alone(), 1_000_000_000)
}
/// A stopped, quiet block that no command mutes.
fn facts(now_ns: u64) -> Block {
    Block {
        now_ns,
        playing: false,
        rate: RATE,
        frames: N,
        peak: 0.0,
        rising: false,
        muted: false,
        release: 0,
        action: 0,
        take: 0,
    }
}

#[test]
fn soundsafe_02_no_word_of_the_command_never_opens_its_interval() {
    let mut old = owner();
    old.command(1, 11, HELD);
    old.command(1, 11, 0); // an empty callback reports nothing
    let _ = old.at(|b| b.frames = 0);
    let mut new = old.next();
    drop(old);
    new.now_ns += 60_000 * MS;
    assert_eq!(new.plays_until_open(6_000), None);
    assert_eq!(new.hold.inherited(), HELD);
}

#[test]
fn soundsafe_03_a_measured_delay_never_turns_playing_time_into_a_deadline() {
    let mut old = owner();
    old.command(1, 11, STOPPED); // its own delay is known, PRE has stopped
    let mut new = old.next();
    drop(old);
    new.now_ns += 60_000 * MS;
    for _ in 0..2_000 {
        assert_eq!(new.at(|_| {}), Verdict::Clear); // stopped DAW: no time at all
    }
    assert_eq!(new.plays_until_open(1_000), Some(400));
}

#[test]
fn soundsafe_05_a_press_opens_only_what_was_there_when_pressed() {
    let mut first = owner();
    let mut second = first.next();
    first.command(1, 11, HELD);
    first.press();
    second.now_ns = first.now_ns;
    second.command(2, 22, HELD); // begins after the press
    let mut new = second.next();
    assert_eq!(first.play(), Verdict::Pass);
    drop(second);
    assert_eq!(new.plays_until_open(1_000), None);
    new.press();
    assert_eq!(new.play(), Verdict::Pass);
}

#[test]
fn soundsafe_06_a_bridge_without_a_successor_ends_when_the_daw_plays() {
    let mut post = owner();
    post.command(1, 11, HELD);
    post.command(1, 11, release_word(4_800, true));
    for _ in 0..1_000 {
        assert_eq!(post.at(|b| (b.action, b.take) = (1, 11)), Verdict::Clear);
    }
    // No take can follow any more, and its delay has long passed.
    let opened = (0..1_000)
        .find(|_| post.at(|b| (b.playing, b.action, b.take) = (true, 1, 11)) == Verdict::Pass);
    assert_eq!(opened, Some(0));
}

#[test]
fn soundsafe_07_the_stopped_receipt_reaches_the_new_post_at_any_time() {
    let mut old = owner();
    old.command(1, 11, HELD);
    let guard = Arc::clone(&old.hold.guard);
    let mut new = old.next();
    drop(old);
    assert_eq!(new.plays_until_open(500), None);
    assert!(!guard.prove(12) && !guard.prove(0)); // never another run's receipt
    assert_eq!(new.hold.inherited(), HELD);
    assert!(guard.prove(11) && guard.prove(11));
    assert_eq!(new.hold.inherited(), HELD | STOPPED);
    assert_eq!(new.plays_until_open(1_000), Some(401));
    // 93: the first one had not waited to the end, and it may come back.
    assert_eq!(new.next().plays_until_open(1_000), Some(401));
    let last = new.next();
    last.press();
    assert_eq!(last.next().play(), Verdict::Rise); // nothing is left to wait for
}

/// Nobody can hand over how much of the time has passed, so nobody can count
/// it twice: a POST that replaces another one waits the whole time itself.
#[test]
fn soundsafe_09_replacing_post_never_opens_early() {
    let mut post = owner();
    post.command(1, 11, HELD | STOPPED);
    for _ in 0..3 {
        for _ in 0..399 {
            assert_eq!(post.play(), Verdict::Clear);
        }
        let next = post.next();
        post = next; // the old one is destroyed here
    }
    assert_eq!(post.plays_until_open(1_000), Some(401));
}

#[test]
fn soundsafe_09_several_new_posts_never_count_the_same_time_twice() {
    let mut old = owner();
    old.command(1, 11, HELD | STOPPED);
    let mut posts = [old.next(), old.next(), old.next()];
    drop(old);
    for k in 0..400 {
        for post in &mut posts {
            assert_eq!(post.play(), Verdict::Clear, "block {k}");
        }
    }
    // All of them still clear the block in which one reaches four seconds.
    let last: Vec<_> = posts.iter_mut().map(Post::play).collect();
    assert_eq!(last, [Verdict::Clear; 3]);
    let open: Vec<_> = posts.iter_mut().map(Post::play).collect();
    assert_eq!(open, [Verdict::Pass; 3]);
}

#[test]
fn soundsafe_10_a_rate_change_keeps_the_fraction_of_a_sample() {
    let mut post = owner();
    post.command(1, 11, HELD | STOPPED);
    for (rate, frames) in [(48_000, 1), (96_000, 383_997), (96_000, 1)] {
        let verdict = post.at(|b| (b.playing, b.rate, b.frames) = (true, rate, frames));
        assert_eq!(verdict, Verdict::Clear);
    }
    assert_eq!(post.play(), Verdict::Pass);
}

/// Rates that do not divide the unit of time: what is counted is never more
/// than what has passed, and at most a unit per change of the rate less.
#[test]
fn soundsafe_10_an_odd_rate_is_never_counted_longer_than_it_was() {
    const ODD: [u32; 4] = [47_999, 8_001, 191_999, 44_101];
    let all: u128 = ODD.iter().map(|&rate| u128::from(rate)).product();
    let rest = Rest::default();
    rest.start(u64::MAX);
    let mut passed = 0_u128;
    for step in 0..400_u32 {
        let mut block = facts(0);
        block.rate = ODD[(step * step % 7 % 4) as usize];
        block.frames = 1 + step * 37 % 512;
        rest.count(&block);
        passed += u128::from(block.frames) * u128::from(SECOND) * (all / u128::from(block.rate));
        let counted = u128::from(u64::MAX - rest.left()) * all;
        assert!(counted <= passed && passed - counted < 3 * all, "{step}");
    }
}

#[test]
fn soundsafe_11_an_old_release_never_touches_a_newer_interval() {
    let mut first = owner();
    let mut second = first.next();
    first.command(1, 11, HELD);
    second.now_ns = first.now_ns;
    second.command(2, 22, HELD);
    first.command(1, 11, release_word(0, false)); // ends after the second began
    let mut new = second.next();
    assert_eq!(first.play(), Verdict::Pass);
    drop((first, second));
    assert_eq!(new.plays_until_open(1_000), None);
}

/// 107: until it is back in full, and for 10 s after that, whoever takes its
/// place rises again, also in the middle of a rise.
#[test]
fn soundsafe_12_a_post_replaced_while_rising_starts_from_zero() {
    let mut post = owner();
    post.command(1, 11, HELD);
    post.press();
    assert_eq!(post.at(|b| b.rising = true), Verdict::Pass);
    let mut soon = post.next();
    drop(post); // it has heard 10 ms of the 20 ms
    for late in [0, 60_000] {
        soon.now_ns += late * MS; // 68: however late its host calls it first
        assert_eq!(soon.play(), Verdict::Rise); // the output does the 20 ms
        let next = soon.next(); // replaced in the middle of that
        drop(std::mem::replace(&mut soon, next));
    }
    assert_eq!(soon.play(), Verdict::Rise);
    assert_eq!(soon.at(|b| b.rising = true), Verdict::Pass);
    let full = soon.now_ns;
    assert_eq!(soon.play(), Verdict::Pass);
    for (after, verdict) in [(1, Verdict::Pass), (0, Verdict::Rise)] {
        let now = full + 10_000 * MS + after;
        let mut later = Post::new(soon.hold.successor_at(now), now);
        assert_eq!(later.play(), verdict, "{after}");
    }
}

/// 68: only a POST that was created into a mute, or soon after one, rises.
#[test]
fn soundsafe_68_a_post_that_was_there_before_never_rises() {
    let mut runs = owner();
    let mut before = runs.next(); // not called until all of it is over
    runs.command(1, 11, HELD);
    runs.press();
    assert_eq!(runs.play(), Verdict::Pass);
    before.now_ns = runs.now_ns;
    assert_eq!(before.play(), Verdict::Pass);
}

#[test]
fn soundsafe_25_an_older_action_number_begins_an_interval_of_its_own() {
    let mut post = owner();
    post.command(8, 81, HELD);
    post.command(8, 81, release_word(0, false));
    post.command(7, 71, HELD); // prepared before 8, started after it
    let mut new = post.next();
    drop(post);
    assert_eq!(new.plays_until_open(500), None);
    assert!(new.hold.prove(71));
    assert_eq!(new.plays_until_open(1_000), Some(401));
}

#[test]
fn a_post_created_during_one_take_is_not_muted_by_the_next() {
    let mut post = owner();
    post.command(1, 11, HELD);
    let mut other = post.next();
    assert_eq!(other.play(), Verdict::Clear);
    post.command(1, 11, release_word(0, true));
    assert_eq!(other.play(), Verdict::Clear); // the news of its end
    post.now_ns = other.now_ns;
    post.command(1, 12, HELD);
    assert_eq!(other.play(), Verdict::Pass);
}

/// HN N1847: the same POST starting something else is no evidence for what a
/// later POST inherited from it.
#[test]
fn a_new_take_never_opens_what_a_later_post_inherited() {
    // Unproven: PRE of the first run may still sound.
    let mut old = owner();
    old.command(1, 11, HELD);
    let mut new = old.next();
    old.command(2, 22, HELD);
    assert_eq!(new.plays_until_open(1_000), None);
    assert!(new.hold.prove(11));
    old.command(3, 33, HELD);
    assert_eq!(new.plays_until_open(1_000), Some(401));
    // 91: ended with 50 ms of its delay left. Whether a next take is to come is
    // no news for others: the block with the news, and five.
    for bridge in [false, true] {
        let mut old = owner();
        old.command(1, 11, HELD);
        old.command(1, 11, release_word(2_400, bridge));
        let mut new = old.next();
        old.command(1, 12, HELD);
        let muted = (0..500)
            .take_while(|_| {
                old.command(1, 12, 0); // both are called, like in a DAW
                new.now_ns = old.now_ns;
                new.at(|_| {}) == Verdict::Clear
            })
            .count();
        assert_eq!(muted, 6, "{bridge}");
    }
}

#[test]
fn threads_that_prove_and_count_never_open_an_unproven_interval() {
    use std::sync::atomic::AtomicBool;
    for round in 1..=200_u64 {
        let mut old = owner();
        old.command(round, round, HELD);
        let guard = Arc::clone(&old.hold.guard);
        let posts = [old.next(), old.next()];
        let mut second = old.next();
        second.command(1_000 + round, 1_000 + round, HELD); // follows no proof
        let mut newest = second.next();
        drop(old);
        let proven = AtomicBool::new(false);
        std::thread::scope(|scope| {
            for mut post in posts {
                let proven = &proven;
                scope.spawn(move || {
                    while post.play() == Verdict::Clear {
                        std::hint::spin_loop();
                    }
                    assert!(proven.load(Ordering::Acquire));
                });
            }
            scope.spawn(|| {
                proven.store(true, Ordering::Release);
                assert!(guard.prove(round));
            });
        });
        assert_eq!(newest.play(), Verdict::Clear, "round {round}");
        assert_eq!(newest.hold.inherited(), HELD);
    }
}

#[path = "measure_signal_post_guard_audit2_tests.rs"]
mod audit2;
#[path = "measure_signal_post_guard_audit3_tests.rs"]
mod audit3;
#[path = "measure_signal_post_guard_audit4_tests.rs"]
mod audit4;
#[path = "measure_signal_post_guard_audit5_tests.rs"]
mod audit5;
#[path = "measure_signal_post_guard_audit6_tests.rs"]
mod audit6;
#[path = "measure_signal_post_order_tests.rs"]
mod order;
#[path = "measure_signal_post_table_tests.rs"]
mod table;
