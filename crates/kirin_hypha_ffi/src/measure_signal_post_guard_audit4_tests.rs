// The findings of the fourth sound-safety audit, on the same fixture.
use super::*;

/// 75, 79: whoever has waited lets only itself pass.
#[test]
fn soundsafe_75_nobody_opens_an_output_that_has_not_waited_itself() {
    let mut runs = owner();
    runs.command(1, 11, HELD | STOPPED);
    let mut new = runs.next();
    assert_eq!(new.plays_until_open(1_000), Some(401));
    runs.now_ns = new.now_ns;
    runs.command(1, 11, HELD | STOPPED); // its own output is still cleared
    assert_eq!(new.play(), Verdict::Pass);
    // The first POST still waits, so one that replaces it waits as well.
    let mut other = new.next();
    assert_eq!(other.play(), Verdict::Clear);
    assert_eq!(runs.plays_until_open(1_000), Some(400));
    assert_eq!(other.plays_until_open(1_000), Some(400));
    // Now all have waited: a POST made from here on only rises.
    assert_eq!(other.next().play(), Verdict::Rise);
}

/// 78: a take without a place for its protection never starts.
#[test]
fn soundsafe_78_the_take_that_finds_no_place_is_refused() {
    let first = owner();
    let mut posts: Vec<Post> = (0..SLOTS).map(|_| first.next()).collect();
    for (i, post) in posts.iter_mut().enumerate() {
        assert!(first.hold.reserve(900) && !first.hold.reserve(0));
        first.give_back(900); // a take that never muted anything
        post.command(1 + i as u64, 11 + i as u64, HELD);
    }
    assert!(!first.hold.reserve(900));
    let mut later = posts[0].next();
    assert!(first.hold.prove(11));
    assert_eq!(posts[0].plays_until_open(1_000), Some(401));
    assert!(!first.hold.reserve(900)); // another POST still waits for it
    assert_eq!(later.plays_until_open(1_000), None); // for all the others
    assert!(first.hold.reserve(900) && !first.hold.reserve(901));
    posts[1].press();
    assert!(first.hold.reserve(901) && !first.hold.reserve(902));
    // The last POST that waited is gone without having waited to the end.
    let last = posts.pop().unwrap();
    assert!(first.hold.prove(10 + SLOTS as u64));
    drop((last, later));
    assert!(!first.hold.reserve(902));
    assert_eq!(first.next().play(), Verdict::Clear);
}

/// 34, 35: created after a take was given its place, called after its mute.
#[test]
fn soundsafe_34_a_post_made_just_before_the_first_muted_block_is_muted_too() {
    let runs = owner();
    let mut before = runs.next();
    assert!(runs.hold.reserve(11));
    let mut new = runs.next();
    assert_eq!(new.play(), Verdict::Pass); // nothing is muted yet
    let mut block = facts(runs.now_ns);
    (block.muted, block.action, block.take, block.release) = (true, 1, 11, HELD);
    assert_eq!(runs.hold.observe(&block), Verdict::Pass);
    assert_eq!(new.play(), Verdict::Clear);
    assert_eq!(before.play(), Verdict::Pass);
    drop(runs);
    assert_eq!(new.plays_until_open(1_000), None);
}

/// 70, 71, 77, 80: the command has no clock and no press of its own; it ends
/// in the block at whose start its POST waits no more.
#[test]
fn soundsafe_70_the_command_ends_where_its_post_has_waited() {
    for press in [false, true] {
        let mut runs = owner();
        assert!(!runs.starts(11)); // not begun
        runs.command(1, 11, HELD);
        assert!(!runs.starts(11));
        assert!(!runs.starts(0));
        if press {
            runs.press();
        } else {
            runs.command(1, 11, HELD | STOPPED);
            for block in 0..400 {
                assert!(!runs.starts(11), "{block}");
                let verdict = runs.at(|b| {
                    (b.muted, b.playing) = (true, true);
                    (b.action, b.take, b.release) = (1, 11, HELD | STOPPED);
                });
                assert_eq!(verdict, Verdict::Pass);
            }
        }
        assert!(!runs.starts(12)); // never another run
        assert!(runs.starts(11));
        assert_eq!(runs.play(), Verdict::Pass);
        runs.command(2, 22, HELD);
        assert!(!runs.starts(22));
    }
}

/// 76: an announced next take that never comes, and nobody says so.
#[test]
fn soundsafe_76_an_output_never_waits_forever_for_the_next_take() {
    let mut runs = owner();
    runs.command(1, 11, HELD);
    runs.command(1, 11, release_word(4_800, true));
    let mut other = runs.next();
    let waits = |post: &mut Post| {
        let same = |b: &mut Block| (b.action, b.take) = (1, 11);
        post.at(same) == Verdict::Clear
    };
    // 91, 92: only the output that is measured waits for it. Another one waits
    // for its own rest of the delay, also if the first is not called any more.
    for block in 0..11 {
        assert!(waits(&mut other), "{block}");
    }
    assert!(!waits(&mut other));
    for block in 0..2_999 {
        assert!(waits(&mut runs), "{block}");
    }
    assert!(!waits(&mut runs));
}

/// 69: what the block with the news brings is heard, though not counted.
#[test]
fn soundsafe_69_a_loud_block_with_the_news_asks_for_a_quiet_second() {
    for (rest, blocks) in [(0, 100), (480, 100), (96_000, 200)] {
        let mut runs = owner();
        runs.command(1, 11, HELD);
        let mut other = runs.next();
        assert_eq!(other.at(|_| {}), Verdict::Clear);
        runs.command(1, 11, release_word(rest, false));
        assert_eq!(other.at(|b| b.peak = 1.0), Verdict::Clear);
        let muted = (0..500).take_while(|_| other.at(|_| {}) == Verdict::Clear);
        assert_eq!(muted.count(), blocks, "{rest}");
    }
}

/// 82, 90: a chain that hums was learnt by the POST that was there before; one
/// that waits for two chains knows for each what is quiet there.
#[test]
fn soundsafe_82_a_new_post_knows_what_was_quiet_for_each_old_one() {
    let hum = 1.0e-3; // -60 dBFS
    let muted = |hums: bool, silent: bool| {
        let mut noisy = owner();
        let mut runs = [noisy.next()];
        for _ in 0..200 {
            assert_eq!(noisy.at(|b| b.peak = hum), Verdict::Pass);
        }
        if hums {
            noisy.command(1, 11, HELD);
        }
        if silent {
            runs[0].command(2, 22, HELD);
        }
        let mut new = noisy.next();
        if hums {
            noisy.command(1, 11, release_word(0, false));
        }
        if silent {
            runs[0].command(2, 22, release_word(0, false));
        }
        (0..500)
            .take_while(|_| new.at(|b| b.peak = hum) == Verdict::Clear)
            .count()
    };
    assert_eq!(muted(true, false), 1); // only the block with the news
    assert_eq!(muted(false, true), 500); // there it is a sound
    assert_eq!(muted(true, true), 500);
}
