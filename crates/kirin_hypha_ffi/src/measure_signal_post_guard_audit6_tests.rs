// The findings of the sixth sound-safety audit, on the same fixture.
use super::*;
use std::sync::Mutex;

const LATER: u64 = 60_000 * MS;
type Slot = std::cell::RefCell<Option<Box<dyn FnOnce()>>>;
fn moment(at: &'static std::thread::LocalKey<Slot>, act: impl FnOnce() + 'static) {
    at.set(Some(Box::new(act)));
}

/// 116: PRE has stopped, and what it sent is still on its way into the
/// recording. Another POST's press gives back that other output alone.
#[test]
fn soundsafe_116_a_press_elsewhere_never_ends_a_recording() {
    for proven in [false, true] {
        let mut runs = owner();
        runs.command(1, 11, HELD | STOPPED);
        let mut other = runs.next();
        assert_eq!(other.play(), Verdict::Clear);
        assert!(!proven || runs.hold.prove(11));
        other.press();
        assert_eq!(other.play(), Verdict::Pass); // it rises by itself
        assert!(!runs.starts(11)); // the recording goes on
        runs.command(1, 11, HELD | STOPPED);
        let mut third = runs.next();
        assert_eq!(third.play(), Verdict::Clear);
        // The user can still end it where it is measured.
        runs.press();
        assert!(runs.starts(11));
        assert_eq!(third.play(), Verdict::Pass);
    }
}

/// 116: once the take is over, however it ended, one press is for everybody.
#[test]
fn soundsafe_116_a_press_is_for_all_once_the_take_is_over() {
    for ending in 0..5 {
        let mut runs = Post::new(KirinPostHold::default(), 1_000 * MS);
        let mut owner_of_the_take = Reservation::of(11);
        assert!(owner_of_the_take.is_some());
        // Also a take of which nobody has learned that PRE has stopped.
        runs.command(1, 11, if ending == 4 { HELD } else { HELD | STOPPED });
        let other = runs.next();
        let mut third = runs.next();
        match ending {
            0 => runs.command(1, 11, release_word(96_000, false)),
            1 => drop(std::mem::replace(&mut runs, other.next())),
            // Its command is gone without a word. A single block without it is
            // no end yet: the press of another POST returns only that one.
            2 => {
                assert_eq!(runs.at(|_| {}), Verdict::Clear);
                let early = runs.next();
                early.press();
                assert_eq!(third.play(), Verdict::Clear);
                owner_of_the_take = None; // its owner is gone too
            }
            _ => owner_of_the_take = None,
        }
        assert_eq!(third.play(), Verdict::Clear);
        other.press();
        assert_eq!(third.play(), Verdict::Pass, "{ending}");
        assert_ne!(runs.play(), Verdict::Clear, "{ending}");
        drop(owner_of_the_take);
    }
}

/// 116: between two takes of one action it still measures, whoever drops the
/// first of them, until no other one can follow.
#[test]
fn soundsafe_116_a_press_elsewhere_changes_nothing_between_two_takes() {
    for ending in 0..4 {
        let owner_of = |take| Reservation::of(take).unwrap();
        let mut runs = Post::new(KirinPostHold::default(), 1_000 * MS);
        let first = owner_of(11);
        runs.command(1, 11, HELD);
        runs.command(1, 11, release_word(4_800, true));
        drop(first); // it has ended
        let same = |b: &mut Block| (b.action, b.take) = (1, 11);
        for _ in 0..50 {
            runs.next().press();
            assert_eq!(runs.at(same), Verdict::Clear);
        }
        let last = runs.next();
        let expected = match ending {
            0 => {
                let _second = owner_of(12);
                runs.command(1, 12, HELD);
                last.press(); // means the first one
                runs.next().press();
                Verdict::Clear
            }
            // None follows: its own rest was over long ago, and it is dim.
            1 => {
                runs.hold.end_bridge();
                last.press();
                assert_eq!(runs.next().play(), Verdict::Rise);
                Verdict::Pass
            }
            2 => runs.at(|b| (b.action, b.take, b.playing) = (1, 11, true)),
            _ => runs.at(|b| (b.action, b.take) = (2, 0)),
        };
        assert_eq!(runs.at(same), expected, "{ending}");
        runs.press();
    }
}

/// 117: from the first moment in which a take can be ended, a POST that is
/// made knows that this output is not back in full.
#[test]
fn soundsafe_117_an_output_is_known_to_be_dim_before_it_can_be_replaced() {
    let hold = Arc::new(KirinPostHold::alone());
    assert!(hold.reserve(11));
    let (made, message) = (Arc::new(Mutex::new(None)), Arc::clone(&hold));
    let new = Arc::clone(&made);
    moment(&guard::WHEN_BEGUN, move || {
        message.press_now();
        *new.lock().unwrap() = Some(message.successor_at(LATER));
    });
    let mut block = facts(LATER);
    (block.muted, block.action, block.take, block.release) = (true, 1, 11, HELD);
    hold.observe(&block);
    let new = made.lock().unwrap().take().unwrap();
    assert_eq!(Post::new(new, LATER).play(), Verdict::Rise);
}

/// 117: the same for a POST that only waits for the take of another one.
#[test]
fn soundsafe_117_a_waiting_output_says_so_before_it_is_muted() {
    let mut runs = owner();
    assert!(runs.hold.reserve(11));
    let waits = Arc::new(runs.hold.successor_at(runs.now_ns));
    runs.command(1, 11, HELD);
    runs.now_ns += LATER;
    let (runs, made) = (Arc::new(Mutex::new(Some(runs))), Arc::new(Mutex::new(None)));
    let (first, new) = (Arc::clone(&runs), Arc::clone(&made));
    let guard = Arc::clone(&waits.guard);
    moment(&guard::WHEN_DIM, move || {
        // The measured output is back in full for long before this block ends.
        let mut runs = first.lock().unwrap().take().unwrap();
        runs.press();
        assert_ne!(runs.play(), Verdict::Clear);
        assert_eq!(runs.play(), Verdict::Pass);
        let now_ns = runs.now_ns + LATER;
        *new.lock().unwrap() = Some(KirinPostHold::with_guard(guard, now_ns));
    });
    // It has said so and then looked again: this block is not muted any more.
    assert_ne!(waits.observe(&facts(2 * LATER)), Verdict::Clear);
    let new = made.lock().unwrap().take().unwrap();
    assert_eq!(Post::new(new, 3 * LATER).play(), Verdict::Rise);
}

/// 118: the press that ends the first take falls into the first block of the
/// second one, when others can see it running and it has no number yet.
#[test]
fn soundsafe_118_a_press_never_means_a_take_that_is_just_beginning() {
    let mut runs = owner();
    let mut second = runs.next();
    runs.command(1, 11, HELD);
    assert!(runs.hold.reserve(22));
    let waits = Arc::new(runs.hold.successor_at(runs.now_ns)); // for both
    let message = Arc::clone(&waits);
    moment(&guard::WHEN_RUNNING, move || {
        message.note_seen();
        assert!(message.press()); // the first one
    });
    second.command(2, 22, HELD);
    let mut waits = Post::new(Arc::into_inner(waits).unwrap(), second.now_ns);
    assert_eq!(waits.play(), Verdict::Clear);
    waits.press(); // the next press does mean it
    assert_ne!(waits.play(), Verdict::Clear);
    second.command(2, 22, HELD); // and leaves it to the one that measures
}

/// 119: a take that is only prepared touches no output, however many POSTs are
/// made meanwhile, and also if it is never begun.
#[test]
fn soundsafe_119_a_prepared_take_changes_no_output() {
    let mut runs = owner();
    assert!(runs.hold.reserve(11));
    let mut idle = runs.next(); // never called
    let mut last = idle.next();
    for _ in 0..3 {
        assert_eq!(last.next().play(), Verdict::Pass);
        assert_eq!(last.play(), Verdict::Pass);
        last = last.next();
    }
    runs.give_back(11);
    assert!(runs.hold.reserve(12)); // the same place again
    assert_eq!(idle.play(), Verdict::Pass);
    assert_eq!(runs.play(), Verdict::Pass);
}

/// 119: a POST made before the first muted block, and called after the last
/// one, may have taken the place of the one that was muted.
#[test]
fn soundsafe_119_a_take_that_came_and_went_before_the_first_block_makes_it_rise() {
    for (again, presses) in [(false, false), (true, false), (false, true)] {
        let mut runs = owner();
        assert!(runs.hold.reserve(11));
        let mut new = runs.next();
        runs.command(1, 11, HELD);
        if presses {
            new.press();
        } else {
            runs.press();
        }
        if again {
            assert!(runs.hold.reserve(12)); // its place is another one's now
        }
        new.now_ns += LATER;
        assert_eq!(new.play(), Verdict::Rise, "{again} {presses}");
        assert_eq!(new.play(), Verdict::Pass);
    }
}

/// 120: a callback without an output changes nothing, whatever is over by then.
#[test]
fn soundsafe_120_an_empty_block_never_ends_a_wait() {
    for empty in [0, 5] {
        for tail in [false, true] {
            let mut runs = owner();
            runs.command(1, 11, HELD | STOPPED);
            if tail {
                runs.command(1, 11, release_word(0, false));
            } else {
                for _ in 0..400 {
                    assert!(!runs.starts(11));
                    let _ = runs.at(|b| {
                        (b.muted, b.playing, b.action) = (true, true, 1);
                        (b.take, b.release) = (11, HELD | STOPPED);
                    });
                }
            }
            for _ in 0..empty {
                let none = Block {
                    frames: 0,
                    take: 11,
                    ..facts(runs.now_ns + LATER)
                };
                assert!(!runs.hold.starts_block(&none));
                assert_eq!(runs.hold.observe(&none), Verdict::Pass);
            }
            assert!(runs.hold.holding());
            // Deleted before it has returned: a later one has to wait as well.
            runs.now_ns += LATER;
            let mut again = runs.next();
            drop(runs);
            assert_eq!(again.at(|_| {}), Verdict::Clear, "{empty} {tail}");
        }
    }
}

/// 120: the press is told to the command also in an empty block.
#[test]
fn soundsafe_120_a_pressed_command_ends_in_an_empty_block_too() {
    let mut runs = owner();
    runs.command(1, 11, HELD);
    runs.press();
    let none = Block {
        frames: 0,
        take: 11,
        ..facts(runs.now_ns)
    };
    assert!(runs.hold.starts_block(&none));
}

/// 121: what was over while the DAW gave no blocks is over in the first one,
/// and nothing that this block brings makes it longer.
#[test]
fn soundsafe_121_a_wait_that_ended_without_blocks_is_not_made_longer() {
    let same = |b: &mut Block| (b.action, b.take) = (1, 11);
    for peak in [0.0, 1.0, f32::NAN] {
        let mut runs = owner();
        runs.command(1, 11, HELD);
        runs.command(1, 11, release_word(0, true));
        assert_eq!(runs.at(same), Verdict::Clear);
        runs.now_ns += LATER;
        let loud = |b: &mut Block| (b.action, b.take, b.peak) = (1, 11, peak);
        assert_eq!(runs.at(loud), Verdict::Pass, "{peak}");
    }
    // What was not over yet is counted from there, and not anew.
    let mut runs = owner();
    runs.command(1, 11, HELD);
    runs.command(1, 11, release_word(48_000, true));
    for _ in 0..40 {
        assert_eq!(runs.at(same), Verdict::Clear);
    }
    runs.now_ns += LATER;
    let left = (0..500).take_while(|_| runs.at(same) == Verdict::Clear);
    assert_eq!(left.count(), 60);
}

/// 126: until a press or a proof is really there, every output stays muted: the
/// last moment before it, in a fixed order.
#[test]
fn soundsafe_126_nothing_opens_in_the_moment_before_it_may() {
    for proof in [false, true] {
        let mut runs = owner();
        runs.command(1, 11, HELD);
        let waits = Arc::new(runs.hold.successor_at(runs.now_ns));
        let before = Arc::clone(&waits);
        moment(&guard::WHEN_MOVES, move || {
            for k in 0..3 {
                let block = Block {
                    playing: true,
                    ..facts(LATER + k)
                };
                assert_eq!(before.observe(&block), Verdict::Clear);
            }
            assert_eq!(before.inherited(), HELD);
        });
        if proof {
            assert!(runs.hold.prove(11));
            assert_eq!(waits.inherited(), HELD | STOPPED);
        } else {
            runs.press();
            assert_eq!(waits.inherited(), 0);
        }
    }
}

/// 128: a take whose place was given back before its first muted block came
/// through writes nothing into it: it is another one's by now.
#[test]
fn soundsafe_128_a_late_first_block_leaves_the_next_take_alone() {
    let runs = owner();
    assert!(runs.hold.reserve(11));
    let old = runs.hold.guard.reserved(11).unwrap();
    runs.give_back(11);
    assert!(runs.hold.reserve(22));
    let new = runs.hold.guard.reserved(22).unwrap();
    assert_eq!(new.0, old.0);
    let guard = &runs.hold.guard;
    assert!(!guard.begin(old, &runs.hold.output, 0.5, runs.now_ns));
    let slot = guard.slot(new.0);
    assert_eq!(slot.word().serial(), new.1);
    assert!(slot.quiet() == 0.0 && !slot.has_begun(new.1) && guard.begun() == 0);
    assert!(!runs.hold.holding() && !guard.slot(new.0).word().shut());
    assert!(guard.reserved(22).is_some());
}
