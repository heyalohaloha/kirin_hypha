// The findings of the third sound-safety audit, on the same fixture.
use super::*;

/// 48: the last protected block is muted for a POST that joins only then.
#[test]
fn soundsafe_48_a_post_that_joins_last_is_never_let_through() {
    for frames in [240, 480, 512] {
        let mut old = owner();
        old.command(1, 11, HELD | STOPPED);
        let mut first = old.next();
        drop(old);
        for _ in 0..400 {
            assert_eq!(first.play(), Verdict::Clear); // 3.99 s of them are counted
        }
        let mut second = first.next();
        drop(first);
        let joined = second.at(|b| (b.playing, b.frames) = (true, frames));
        assert_eq!(joined, Verdict::Clear);
        assert_eq!(second.plays_until_open(1_000), Some(400));

        let mut old = owner();
        old.command(1, 11, release_word(240, false));
        let mut second = old.next();
        drop(old);
        for expected in [Verdict::Clear, Verdict::Clear, Verdict::Pass] {
            assert_eq!(second.at(|b| b.frames = frames), expected);
        }
    }
}

/// 49: the delay begins after the block in which the command ends, whoever
/// hears of it in the same block.
#[test]
fn soundsafe_49_nobody_counts_the_block_in_which_the_command_ends() {
    let mut runs = owner();
    runs.command(1, 11, HELD);
    let mut other = runs.next();
    assert_eq!(other.at(|_| {}), Verdict::Clear);
    other.now_ns += 300 * MS;
    runs.now_ns = other.now_ns;
    runs.command(1, 11, release_word(240, false));
    assert_eq!(other.at(|b| b.frames = 512), Verdict::Clear); // the same block
    assert_eq!(other.at(|b| b.frames = 512), Verdict::Clear); // holds the 240
    assert_eq!(runs.at(|b| b.frames = 512), Verdict::Clear);
    assert_eq!(other.at(|b| b.frames = 512), Verdict::Pass);
    assert_eq!(runs.at(|b| b.frames = 512), Verdict::Pass);
}

/// 50, 64: no POST adds to, uses up or blocks the time of another one.
#[test]
fn soundsafe_50_every_post_counts_all_four_seconds_itself() {
    let mut old = owner();
    old.command(1, 11, HELD | STOPPED);
    let (mut a, mut b, mut empty) = (old.next(), old.next(), old.next());
    drop(old);
    for block in 0..200 {
        assert_eq!(a.play(), Verdict::Clear, "{block}");
        let _ = empty.at(|b| (b.playing, b.frames) = (true, 0));
    }
    a.now_ns += 300 * MS;
    b.now_ns = a.now_ns;
    for block in 0..401 {
        assert_eq!(b.play(), Verdict::Clear, "{block}");
    }
    assert_eq!(b.play(), Verdict::Pass);
    // The first block of `a` brought the news: 199 of its own are counted.
    assert_eq!(a.plays_until_open(1_000), Some(201));
}

/// 51, 52: whichever interval opened, and whoever has heard its rise out.
#[test]
fn soundsafe_51_a_post_made_soon_after_any_opening_rises_from_zero() {
    let mut first = owner();
    let mut second = first.next();
    first.command(1, 10, HELD);
    second.now_ns = first.now_ns;
    second.command(2, 20, HELD);
    second.command(2, 20, release_word(0, false));
    assert_eq!(second.play(), Verdict::Pass);
    assert_eq!(second.play(), Verdict::Pass); // its own 20 ms are over
    let mut third = second.next();
    drop(first);
    third.press();
    assert_eq!(third.at(|b| b.frames = 64), Verdict::Rise);
    let mut fourth = third.next();
    drop(third);
    fourth.now_ns += 1_000 * MS;
    assert_eq!(fourth.play(), Verdict::Rise);
}

/// 53: the press on a POST whose own command still mutes is written at once.
#[test]
fn soundsafe_53_a_press_is_kept_when_its_post_is_deleted_right_after() {
    let mut runs = owner();
    runs.command(1, 11, HELD);
    runs.press();
    let mut new = runs.next();
    drop(runs);
    assert_eq!(new.play(), Verdict::Rise);
    assert_eq!(new.hold.inherited(), 0);
}

/// 54: the command had decided this block before it heard of the press.
#[test]
fn soundsafe_54_a_press_during_the_callback_is_never_taken_back() {
    let mut post = owner();
    post.command(1, 11, HELD);
    post.press();
    post.command(1, 11, HELD); // still cleared by the command itself
    let next = post.at(|b| (b.action, b.take, b.release) = (1, 11, DONE));
    assert_eq!(next, Verdict::Pass);
}

/// 54: what begins between the look at the screen and the press is not meant.
#[test]
fn soundsafe_54_a_take_that_begins_during_the_press_stays_protected() {
    let mut post = owner();
    post.command(1, 11, HELD);
    post.hold.note_seen();
    post.command(2, 22, HELD);
    assert!(post.hold.press());
    assert!(!post.hold.press()); // one look, one press
    let mut new = post.next();
    drop(post);
    assert_eq!(new.plays_until_open(1_000), None);
    assert_eq!(new.hold.inherited(), HELD);
}

/// 57, 58: more takes than the first list had room for keep their proof and
/// their protection.
#[test]
fn soundsafe_57_the_ninth_abandoned_take_is_like_the_first() {
    let mut old = owner();
    for i in 0..9 {
        old.command(1 + i, 11 + i, HELD);
    }
    let (mut waits, mut pressed) = (old.next(), old.next());
    pressed.press();
    assert_eq!(pressed.play(), Verdict::Rise);
    assert_eq!(waits.play(), Verdict::Clear); // the ninth is still measuring
    assert_eq!(waits.play(), Verdict::Clear);
    drop(old);
    assert_eq!(waits.plays_until_open(1_000), None);
    assert!(waits.hold.prove(19));
    assert_eq!(waits.plays_until_open(1_000), Some(401));
}

/// 60: an end that meets a proof is never lost.
#[test]
fn soundsafe_60_the_end_is_written_whatever_happens_in_the_same_instant() {
    for round in 0..300 {
        let mut runs = owner();
        runs.command(1, 11, HELD);
        let (mut a, mut b) = (runs.next(), runs.next());
        let guard = Arc::clone(&runs.hold.guard);
        let start = std::sync::Barrier::new(3);
        std::thread::scope(|scope| {
            scope.spawn(|| {
                start.wait();
                guard.prove(11);
            });
            scope.spawn(|| {
                start.wait();
                for _ in 0..2 {
                    let _ = a.at(|_| {}); // too few to open it
                }
            });
            start.wait();
            runs.command(1, 11, release_word(480, false));
        });
        drop(runs); // before its next block
                    // The block with the news, the one with the rest of the delay, and no
                    // 4 s of playing.
        for expected in [Verdict::Clear, Verdict::Clear, Verdict::Pass] {
            assert_eq!(b.at(|_| {}), expected, "{round}");
        }
    }
}

/// 61: over a change of the rate the end comes late, never a sample early.
#[test]
fn soundsafe_61_four_seconds_are_never_a_fraction_of_a_sample_short() {
    let rates = [
        44_100_u32, 48_000, 88_200, 96_000, 176_400, 192_000, 384_000,
    ];
    for from in rates {
        for to in [44_100, 48_000, 96_000, 192_000, 11_025, 47_999] {
            for first in [1, 113, 4_097] {
                let mut old = owner();
                old.command(1, 11, HELD | STOPPED);
                let mut post = old.next();
                drop(old);
                let mut play = |frames, rate| {
                    post.at(|b| (b.playing, b.frames, b.rate) = (true, frames, rate))
                };
                assert_eq!(play(64, from), Verdict::Clear);
                assert_eq!(play(first, from), Verdict::Clear);
                // The most whole samples at the new rate that stay below 4 s.
                let below = (4 * u64::from(from) - u64::from(first)) * u64::from(to);
                let below = (below - 1) / u64::from(from);
                assert_eq!(play(below as u32, to), Verdict::Clear);
                assert_eq!(play(1, to), Verdict::Clear, "{from} {to} {first}");
                let open = play(1, to) == Verdict::Pass || play(1, to) == Verdict::Pass;
                assert!(open, "{from} {to} {first}"); // at most one sample late
            }
        }
    }
}

/// 63: every mute counts for what the notice promises, its own command too.
#[test]
fn soundsafe_63_play_is_only_promised_when_it_ends_every_mute() {
    let mut old = owner();
    old.command(1, 11, HELD | STOPPED);
    let mut post = old.next();
    drop(old);
    assert_eq!(post.hold.inherited(), HELD | STOPPED);
    post.command(2, 22, HELD);
    assert_eq!(post.hold.inherited(), HELD); // its own is not proven
    post.command(2, 22, HELD | STOPPED);
    assert_eq!(post.hold.inherited(), HELD | STOPPED);
    post.command(2, 22, release_word(4_800, false));
    assert_eq!(post.hold.inherited(), HELD); // a rest that ends without playing
    assert_eq!(post.plays_until_open(1_000), Some(400));
    assert_eq!(post.hold.inherited(), 0);
}

/// A take after which another one was announced and never came.
#[test]
fn a_bridge_that_leads_nowhere_ends_with_the_rest_of_its_delay() {
    let mut post = owner();
    post.command(1, 11, HELD);
    post.command(1, 11, release_word(4_800, true));
    let mut other = post.next();
    for _ in 0..4 {
        assert_eq!(post.at(|_| {}), Verdict::Clear);
        assert_eq!(other.at(|_| {}), Verdict::Clear);
    }
    post.hold.end_bridge();
    // 100 ms of its delay, which its own POST has begun to count one block
    // before the other one had the news.
    for _ in 0..6 {
        assert_eq!(post.at(|_| {}), Verdict::Clear);
        assert_eq!(other.at(|_| {}), Verdict::Clear);
    }
    assert_eq!(post.at(|_| {}), Verdict::Pass);
    assert_eq!(other.at(|_| {}), Verdict::Clear);
    assert_eq!(other.at(|_| {}), Verdict::Pass);
}

/// 45, 67: a callback entered twice is cleared without a take that begins. What
/// is known of the last take, and the user's way out of it, stay as they are.
#[test]
fn soundsafe_67_a_cleared_block_without_a_take_forgets_nothing() {
    for pressed in [false, true] {
        let mut post = owner();
        post.command(1, 11, HELD);
        post.command(1, 11, release_word(960, true));
        let mut block = facts(post.now_ns);
        (block.muted, block.action, block.take) = (true, 1, 11);
        assert_eq!(post.hold.observe(&block), Verdict::Pass); // the first of two
        assert!(post.hold.bridging.load(Ordering::Relaxed));
        if pressed {
            post.press();
        } else {
            post.hold.end_bridge();
            assert_eq!(post.at(|_| {}), Verdict::Clear); // and the last one
        }
        assert_eq!(post.at(|_| {}), Verdict::Pass);
    }
}

/// 83: one interval that returned long ago hides no later one.
#[test]
fn soundsafe_83_the_latest_return_counts_whatever_order_they_are_told_in() {
    let mut a = owner();
    let mut b = a.next();
    a.command(1, 11, HELD);
    b.command(2, 22, HELD);
    a.now_ns += 60_000 * MS;
    a.press();
    b.press(); // its clock is a minute behind
    let mut new = a.next();
    assert_eq!(new.play(), Verdict::Rise);

    // The same interval, waited out by two of them.
    let mut old = owner();
    old.command(1, 11, HELD | STOPPED);
    let (mut a, mut b) = (old.next(), old.next());
    a.now_ns += 60_000 * MS;
    for post in [&mut old, &mut a, &mut b] {
        assert!(post.plays_until_open(1_000).is_some());
    }
    assert_eq!(a.next().play(), Verdict::Rise);
}
