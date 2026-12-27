use super::*;

#[test]
fn the_hold_ends_only_after_its_time_and_a_quiet_second() {
    let hold = KirinPostHold::alone();
    let word = release_word(2_000, false);
    assert!(!hold.block(0, false, 1_000, 100, true, true, word, 7)); // the command cleared it
    for _ in 0..15 {
        assert!(hold.block(0, false, 1_000, 100, true, false, 0, 7));
    }
    assert!(hold.block(0, false, 1_000, 100, false, false, 0, 7)); // loud near the end
    for _ in 0..10 {
        assert!(hold.block(0, false, 1_000, 100, true, false, 0, 7));
    }
    assert!(!hold.block(0, false, 1_000, 100, true, false, 0, 7));
}

#[test]
fn a_continuing_take_is_bridged_until_the_next_mutes_or_none_is_left() {
    for ending in 0..3 {
        let hold = KirinPostHold::alone();
        let word = release_word(0, true);
        assert!(!hold.block(0, false, 1_000, 100, true, true, word, 7));
        for _ in 0..50 {
            assert!(hold.block(0, false, 1_000, 100, true, false, 0, 0)); // between takes
            assert!(hold.block(0, false, 1_000, 100, true, false, 0, 7)); // successor not begun
        }
        match ending {
            0 => assert!(!hold.block(0, false, 1_000, 100, true, true, DONE, 7)),
            // The rest was over long ago: nothing more of it is muted.
            1 => assert!(!hold.block(0, false, 1_000, 100, true, false, 0, 9)),
            _ => hold.end_bridge(),
        }
        assert!(!hold.block(0, false, 1_000, 100, true, false, 0, 7));
    }
}
include!("measure_signal_post_hold_n1735_tests.rs");
