// The findings of the second sound-safety audit, on the same fixture. 32, 34 and
// 37 were races over shared time and a list that moved: neither exists any more.
use super::*;

/// 28: every POST that follows an interval clears its last block.
#[test]
fn soundsafe_28_the_last_block_of_a_measured_delay_is_muted_for_every_post() {
    let mut old = owner();
    old.command(1, 11, HELD);
    old.command(1, 11, release_word(960, false)); // two more blocks
    let mut posts = [old.next(), old.next(), old.next()];
    drop(old);
    let muted = Verdict::Clear; // the news, two blocks of delay
    for expected in [muted, muted, muted, Verdict::Pass] {
        for post in posts.iter_mut().rev() {
            assert_eq!(post.at(|_| {}), expected);
        }
    }
}

/// 29: no next take follows while a part of the delay is still in this block.
#[test]
fn soundsafe_29_the_end_of_a_bridge_keeps_the_block_with_the_last_delay() {
    for frames in [240_u32, 512, 4_096] {
        let mut post = owner();
        post.command(1, 11, HELD);
        post.command(1, 11, release_word(240, true));
        post.hold.end_bridge();
        assert_eq!(post.at(|b| b.frames = frames), Verdict::Clear);
        assert_eq!(post.at(|b| b.frames = frames), Verdict::Pass);
    }
}

/// 30: an empty callback after the end reports the old mute once more.
#[test]
fn soundsafe_30_an_empty_callback_after_the_end_begins_no_second_interval() {
    let mut post = owner();
    post.command(1, 11, HELD);
    post.command(1, 11, release_word(4_800, false));
    let empty = post.at(|b| (b.frames, b.muted, b.action, b.take) = (0, true, 1, 11));
    assert_eq!(empty, Verdict::Pass); // the command's own mute, nothing new
    assert_eq!(post.plays_until_open(1_000), Some(10));
    assert!(!post.hold.holding() && post.hold.inherited() == 0);
}

#[test]
fn soundsafe_30_the_stopped_receipt_reaches_every_interval_of_its_run() {
    let mut post = owner();
    post.command(1, 11, HELD);
    post.command(1, 11, release_word(192_000, false));
    post.command(2, 11, HELD); // the same run once more, for whatever reason
    let guard = Arc::clone(&post.hold.guard);
    let mut new = post.next();
    drop(post);
    assert!(guard.prove(11));
    assert_eq!(new.plays_until_open(1_000), Some(401));
}

/// 33: a POST that is called while its DAW stands still keeps nobody waiting.
#[test]
fn soundsafe_33_a_stopped_post_never_keeps_a_playing_one_muted() {
    let mut old = owner();
    old.command(1, 11, HELD | STOPPED);
    let (mut still, mut plays) = (old.next(), old.next());
    drop(old);
    for _ in 0..50 {
        assert_eq!(still.at(|_| {}), Verdict::Clear);
    }
    plays.now_ns = still.now_ns;
    assert_eq!(plays.play(), Verdict::Clear);
    for block in 0..400 {
        assert_eq!(still.at(|_| {}), Verdict::Clear, "{block}");
        assert_eq!(plays.play(), Verdict::Clear, "{block}");
    }
    assert_eq!(plays.play(), Verdict::Pass);
}

/// 36: the press is in the interval, not in the POST that was pressed.
#[test]
fn soundsafe_36_a_press_outlives_the_post_that_took_it() {
    let mut old = owner();
    old.command(1, 11, HELD);
    let pressed = old.next();
    drop(old);
    pressed.press();
    let mut new = pressed.next();
    drop(pressed); // before its first callback
    assert_eq!(new.play(), Verdict::Rise);
    assert_eq!(new.hold.inherited(), 0);
}

/// 39: a stop between two plays takes no part of a sample away.
#[test]
fn soundsafe_39_stopped_blocks_do_not_use_up_the_rest_of_a_play() {
    let mut old = owner();
    old.command(1, 11, HELD | STOPPED);
    let mut post = old.next();
    drop(old);
    assert_eq!(post.play(), Verdict::Clear);
    // Six times 32 000 frames are 4 s exactly; each leaves a third of a tick.
    for i in 1..=6 {
        let played = post.at(|b| (b.playing, b.frames) = (true, 32_000));
        assert_eq!(played, Verdict::Clear);
        let stopped = post.at(|b| b.frames = 256);
        assert_eq!(stopped == Verdict::Pass, i == 6, "{i}");
    }
}

/// 41: "play for 4 s" is only shown when that opens all of it.
#[test]
fn soundsafe_41_one_unproven_interval_asks_for_the_press() {
    let mut old = owner();
    old.command(1, 11, HELD);
    old.command(2, 22, HELD | STOPPED);
    assert_eq!(old.hold.inherited(), HELD); // the first run is not proven
    assert!(old.hold.prove(11));
    assert_eq!(old.hold.inherited(), HELD | STOPPED);
}

/// 43: a press on another POST does not take the measuring one's protection.
#[test]
fn soundsafe_43_a_press_elsewhere_keeps_a_running_take_protected() {
    let mut runs = owner();
    runs.command(1, 11, HELD);
    let mut other = runs.next();
    assert_eq!(other.play(), Verdict::Clear);
    other.press();
    assert_eq!(other.play(), Verdict::Pass);
    assert_eq!(other.hold.inherited(), 0);
    runs.command(1, 11, HELD);
    let mut new = runs.next();
    drop(runs);
    assert_eq!(new.plays_until_open(1_000), None);
    // Its POST is gone and measures no more: this press ends it for all.
    new.press();
    assert_eq!(new.next().play(), Verdict::Rise);
    assert_eq!(new.play(), Verdict::Pass);
    assert_eq!(other.play(), Verdict::Pass);
}
