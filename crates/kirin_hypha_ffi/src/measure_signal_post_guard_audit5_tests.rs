// The findings of the fifth sound-safety audit, on the same fixture.
use super::*;

/// 89: a loud block is a loud one whoever reads it, and one that nobody could
/// read was not quiet.
#[test]
fn soundsafe_89_only_a_quiet_second_ends_a_measured_delay() {
    for peak in [1.0, f32::NAN, f32::INFINITY] {
        let mut runs = owner();
        runs.command(1, 11, HELD);
        let mut other = runs.next();
        runs.command(1, 11, release_word(240, false));
        for _ in 0..500 {
            assert_eq!(other.at(|b| b.peak = peak), Verdict::Clear);
        }
        let quiet = (0..500).take_while(|_| other.at(|_| {}) == Verdict::Clear);
        assert_eq!(quiet.count(), 100, "{peak}");
        // The DAW's own material is loud, too, and says nothing.
        runs.command(1, 12, HELD);
        let mut other = runs.next();
        runs.command(1, 12, release_word(240, false));
        assert_eq!(other.plays_until_open(500), Some(2)); // the news, the delay
        assert_eq!(
            other.at(|b| (b.playing, b.peak) = (true, peak)),
            Verdict::Pass
        );
    }
}

/// 91, 92: the POST that is measured is suspended, or goes on alone. Neither
/// gives or takes a part of the time of another one.
#[test]
fn soundsafe_91_every_post_waits_for_the_delay_itself() {
    for ahead in [0, 500] {
        let mut runs = owner();
        runs.command(1, 11, HELD);
        let mut other = runs.next();
        runs.command(1, 11, release_word(4_800, true));
        for _ in 0..ahead {
            assert_eq!(runs.at(|_| {}), Verdict::Clear);
        }
        runs.hold.end_bridge();
        other.now_ns = runs.now_ns;
        for block in 0..11 {
            assert_eq!(other.at(|_| {}), Verdict::Clear, "{ahead} {block}");
        }
        assert_eq!(other.at(|_| {}), Verdict::Pass);
    }
}

/// 93: a POST that has not waited to the end is deleted, another project waits
/// in its place, and the first one is brought back by an undo.
#[test]
fn soundsafe_93_nobody_waits_in_the_place_of_a_post_that_is_gone() {
    let mut runs = owner();
    runs.command(1, 11, HELD | STOPPED);
    let guard = Arc::clone(&runs.hold.guard);
    drop(runs);
    let new = |now_ns| {
        Post::new(
            KirinPostHold::with_guard(Arc::clone(&guard), now_ns),
            now_ns,
        )
    };
    let mut elsewhere = new(2_000 * MS);
    assert_eq!(elsewhere.plays_until_open(1_000), Some(401));
    let mut again = new(60_000 * MS);
    assert_eq!(again.plays_until_open(1_000), Some(401));
    // One press ends it for every later POST as well.
    let pressed = new(90_000 * MS);
    pressed.press();
    drop((elsewhere, again, pressed));
    assert_eq!(new(100_000 * MS).play(), Verdict::Rise);
    assert_eq!(new(120_000 * MS).play(), Verdict::Pass);
}

/// A POST that is deleted before the take has begun owes nothing.
#[test]
fn soundsafe_93_a_post_that_never_heard_the_take_leaves_nothing_behind() {
    let mut runs = owner();
    assert!(runs.hold.reserve(11));
    drop(runs.next());
    runs.command(1, 11, HELD);
    runs.command(1, 11, release_word(0, false));
    assert_eq!(runs.at(|_| {}), Verdict::Pass);
    assert_eq!(runs.next().play(), Verdict::Rise);
}

/// 94, 95: a block that never comes, or the press, ends the wait; the output
/// itself has not returned before a block of it has.
#[test]
fn soundsafe_94_an_output_that_has_not_returned_is_replaced_by_a_rising_one() {
    for waited in [false, true] {
        for later in [0, 60_000 * MS] {
            let mut runs = owner();
            runs.command(1, 11, HELD);
            if waited {
                runs.command(1, 11, release_word(0, false));
                assert!(!runs.starts(0)); // and the DAW never gives the block
            } else {
                runs.press();
            }
            assert!(!runs.hold.holding());
            runs.now_ns += later;
            // Both while it is still there and once it is gone.
            assert_eq!(runs.next().play(), Verdict::Rise);
            let guard = Arc::clone(&runs.hold.guard);
            let now_ns = runs.now_ns;
            drop(runs);
            let hold = KirinPostHold::with_guard(guard, now_ns + 10_000 * MS);
            assert_eq!(Post::new(hold, now_ns).play(), Verdict::Rise);
        }
    }
}

/// 94: one block of silence is enough, also if the user ends it at once.
#[test]
fn soundsafe_94_an_output_is_not_back_after_its_first_muted_block() {
    let mut runs = owner();
    assert!(runs.hold.reserve(11));
    let mut other = runs.next();
    runs.command(1, 11, HELD);
    other.now_ns = runs.now_ns + 60_000 * MS;
    drop(runs);
    assert_eq!(other.play(), Verdict::Clear);
    other.press();
    assert_eq!(other.next().play(), Verdict::Rise);
}

/// 94: an output whose last block was cleared is not back, however long its
/// processing has stopped: whoever takes its place rises.
#[test]
fn soundsafe_94_a_post_that_stopped_while_waiting_is_not_back() {
    let mut runs = owner();
    assert!(runs.hold.reserve(11));
    let mut stopped = runs.next();
    runs.command(1, 11, HELD);
    stopped.now_ns = runs.now_ns;
    for _ in 0..2 {
        assert_eq!(stopped.play(), Verdict::Clear);
    }
    runs.press();
    for _ in 0..3 {
        assert_ne!(runs.play(), Verdict::Clear);
    }
    runs.now_ns += 60_000 * MS;
    assert_eq!(runs.play(), Verdict::Pass);
    assert_eq!(runs.next().play(), Verdict::Rise);
}

/// 90: a POST that was there before knows its own chain better than the others.
#[test]
fn soundsafe_90_a_waiting_post_judges_its_own_chain_by_what_it_learnt() {
    let hum = 1.0e-3; // -60 dBFS
    for learns in [false, true] {
        let mut runs = owner();
        assert!(runs.hold.reserve(11));
        let mut other = runs.next();
        for _ in 0..200 {
            let peak = if learns { hum } else { 0.0 };
            assert_ne!(other.at(|b| b.peak = peak), Verdict::Clear);
        }
        runs.command(1, 11, HELD);
        runs.command(1, 11, release_word(0, false));
        let muted = (0..500).take_while(|_| other.at(|b| b.peak = hum) == Verdict::Clear);
        assert_eq!(muted.count(), if learns { 1 } else { 500 });
    }
}

/// 97, 98: a place is free again as soon as all have waited, in any order, and
/// takes that are only prepared leave places for those that sound.
#[test]
fn soundsafe_98_as_many_takes_as_can_be_prepared_leave_room_for_others() {
    let mut runs = owner();
    for take in 0..64 {
        assert!(runs.hold.reserve(1_000 + take));
    }
    for take in 1..=200 {
        runs.command(1, take, HELD);
        let mut other = runs.next();
        runs.command(1, take, release_word(480, false));
        assert_eq!(other.at(|_| {}), Verdict::Clear, "{take}"); // it had a place
        for post in [&mut runs, &mut other] {
            assert!((0..3).any(|_| post.at(|_| {}) != Verdict::Clear), "{take}");
        }
    }
}

/// 105: the user pressed what was there; a take that begins while the press is
/// taken in is a later one.
#[test]
fn soundsafe_105_a_take_that_begins_during_the_press_is_not_meant() {
    for before in [false, true] {
        let mut runs = owner();
        assert!(runs.hold.reserve(11));
        let mut other = runs.next();
        let mut looked = other.hold.guard.begun();
        runs.command(1, 11, HELD);
        if before {
            looked = other.hold.guard.begun();
        }
        other.hold.note_until(looked);
        assert_eq!(other.hold.press(), before);
        let expected = if before {
            Verdict::Rise
        } else {
            Verdict::Clear
        };
        assert_eq!(other.play(), expected);
    }
    for round in 0..300 {
        let mut runs = owner();
        runs.command(1, 11, HELD);
        let pressed = runs.next();
        let mut second = pressed.next();
        assert!(second.hold.reserve(22));
        let mut joined = second.next();
        joined.press(); // of the first take: what is left is the second one
        assert_eq!(joined.play(), Verdict::Rise);
        std::thread::scope(|scope| {
            let begins = scope.spawn(|| {
                let before = second.hold.guard.begun();
                second.command(2, 22, HELD);
                before
            });
            joined.hold.note_seen();
            let until = joined.hold.guard.begun();
            let before = begins.join().unwrap();
            if joined.hold.press() {
                assert!(until > before, "{round}");
            } else {
                assert_eq!(joined.play(), Verdict::Clear, "{round}");
            }
        });
    }
}

/// 97, 106, 108: the press, the proof, the last of the 4 s, the command's end
/// and new POSTs, all at once. Whoever wins, each output returns, a take that
/// is not proven opens nobody but the pressed one, and every place is free.
#[test]
fn threads_that_press_prove_count_end_and_join_leave_nothing_behind() {
    use std::sync::atomic::AtomicBool;
    for round in 1..=400_u64 {
        let proven = AtomicBool::new(round % 2 == 0);
        let pressed = AtomicBool::new(false);
        let mut runs = owner();
        runs.command(1, 11, HELD);
        let guard = Arc::clone(&runs.hold.guard);
        let (mut waits, mut returns) = (runs.next(), runs.next());
        if proven.load(Ordering::Relaxed) {
            // All but the last block of the 4 s are over.
            runs.command(1, 11, STOPPED);
            for post in [&mut waits, &mut returns] {
                assert_eq!(post.plays_until_open(400), None);
            }
        }
        let start = std::sync::Barrier::new(6);
        std::thread::scope(|scope| {
            let (start, proven, pressed) = (&start, &proven, &pressed);
            let hold = &returns.hold;
            let block = |k: u64| Block {
                playing: true,
                ..facts(5_000 * MS + k)
            };
            scope.spawn(move || {
                start.wait();
                hold.note_seen();
                pressed.store(true, Ordering::Release);
                assert!(hold.press() || proven.load(Ordering::Acquire));
            });
            scope.spawn(move || {
                start.wait();
                let muted = |k: &u64| hold.observe(&block(*k)) == Verdict::Clear;
                let _ = (0..).take_while(muted).count();
                assert!(pressed.load(Ordering::Acquire) || proven.load(Ordering::Acquire));
            });
            let waits = &mut waits;
            scope.spawn(move || {
                start.wait();
                while waits.play() == Verdict::Clear {}
                assert!(proven.load(Ordering::Acquire));
            });
            let guard = &guard;
            scope.spawn(move || {
                start.wait();
                for _ in 0..round % 7 * 40 {
                    std::hint::spin_loop();
                }
                proven.store(true, Ordering::Release);
                let _ = guard.prove(11);
            });
            scope.spawn(move || {
                start.wait();
                for _ in 0..4 {
                    let hold = KirinPostHold::with_guard(Arc::clone(guard), 5_000 * MS);
                    let mut new = Post::new(hold, 5_000 * MS);
                    while new.play() == Verdict::Clear {}
                    assert!(proven.load(Ordering::Acquire));
                }
            });
            start.wait();
            while !proven.load(Ordering::Acquire) {
                std::hint::spin_loop();
            }
            runs.command(1, 11, STOPPED);
            runs.command(1, 11, release_word(480, false));
            while runs.at(|_| {}) == Verdict::Clear {}
        });
        // Nobody waits any more, and nobody owes anything.
        for take in 0..SLOTS as u64 {
            assert!(guard.reserve(100 + take).is_some(), "{round} {take}");
        }
    }
}

/// 114: the press falls between the two moments in which the take begins to
/// mute: others see it, and its own POST has not finished that block. It ends
/// this take for everybody; it never leaves an interval that nobody ends.
#[test]
fn soundsafe_114_a_press_in_the_first_muted_block_opens_it_for_everybody() {
    let hold = Arc::new(KirinPostHold::alone());
    assert!(hold.reserve(11));
    // Made before that block, so it waits for this take.
    let mut new = Post::new(hold.successor_at(1_000_000_000), 1_000_000_000);
    let message = Arc::clone(&hold);
    guard::WHEN_BEGUN.set(Some(Box::new(move || message.press_now())));
    let mut block = facts(1_000_000_000);
    (block.muted, block.action, block.take, block.release) = (true, 1, 11, HELD);
    hold.observe(&block);
    assert!(hold.starts_block(&block)); // the command ends there
    assert_eq!(new.hold.inherited(), 0);
    assert_eq!(new.at(|_| {}), Verdict::Rise);
}

/// 115: the wait for the next take of one action ends on the clock, also when
/// the DAW gives this output no blocks in the meantime.
#[test]
fn soundsafe_115_the_wait_for_a_next_take_counts_the_time_without_blocks() {
    for (gap, waits) in [(29_900, true), (30_000, false), (60_000, false)] {
        let mut runs = owner();
        runs.command(1, 11, HELD);
        runs.command(1, 11, release_word(0, true));
        let same = |b: &mut Block| (b.action, b.take) = (1, 11);
        assert_eq!(runs.at(same), Verdict::Clear);
        runs.now_ns += gap * MS;
        assert_eq!(runs.at(same) == Verdict::Clear, waits, "{gap}");
    }
}
