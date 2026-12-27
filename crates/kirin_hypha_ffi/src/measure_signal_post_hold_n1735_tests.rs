// Included inside measure_signal_post_hold.rs `mod tests` (N1735; kept here for the line limit).
#[test]
fn n1735_explicit_press_and_measured_tail_have_exact_block_boundaries() {
    for rate in [44_100_u32, 48_000, 96_000, 192_000] {
        for frames in [64_u32, 441, 480, 512, 2048] {
            for playing in [false, true] {
                let hold = KirinPostHold::alone();
                let left = 3 * rate + 17;
                assert!(!hold.block(
                    1,
                    false,
                    rate,
                    frames,
                    true,
                    true,
                    release_word(i64::from(left), false),
                    7
                ));
                assert!(hold.block(2, playing, rate, frames, true, false, 0, 7));
                hold.press_now(); // A: explicit release on the next block
                assert!(!hold.block(3, playing, rate, frames, true, false, 0, 7));
                assert!(!hold.block(4, playing, rate, frames, true, false, 0, 7));
                let timed = KirinPostHold::alone(); // B: measured tail
                assert!(!timed.block(
                    1,
                    false,
                    rate,
                    frames,
                    true,
                    true,
                    release_word(i64::from(left), false),
                    7
                ));
                let countdown = left.div_ceil(frames);
                for i in 1..=countdown + 1 {
                    assert_eq!(
                        timed.block(u64::from(i) + 1, playing, rate, frames, true, false, 0, 7),
                        i <= countdown,
                        "B rate={rate} frames={frames} block={i} boundary={countdown}"
                    );
                }
            }
            // B: sample-rate change scales the remaining duration, not frame count.
            let hold = KirinPostHold::alone();
            assert!(!hold.block(
                1,
                false,
                rate,
                frames,
                true,
                true,
                release_word(i64::from(rate), false),
                7
            ));
            let new_rate = rate * 2;
            let countdown = new_rate.div_ceil(frames);
            for i in 1..=countdown + 1 {
                assert_eq!(
                    hold.block(u64::from(i) + 1, true, new_rate, frames, true, false, 0, 7),
                    i <= countdown,
                    "B rate switch block={i} expected={countdown}"
                );
            }
        }
    }
}

#[test]
fn n1735_inherited_mark_releases_after_four_seconds_playing_with_pre_stop_evidence() {
    for rate in [44_100_u32, 48_000, 96_000, 192_000] {
        for frames in [64_u32, 441, 480, 512, 2048] {
            for before in [0, 4 * rate - 1, 4 * rate, 4 * rate + 1] {
                let owner = KirinPostHold::alone();
                assert!(!owner.block(1, false, rate, frames, true, true, HELD | STOPPED, 7));
                let next = owner.successor();
                drop(owner); // replaced: the new POST counts the time from here
                let mut processed = 0_u32;
                while processed < before {
                    let n = (before - processed).min(frames);
                    processed += n;
                    assert!(next.block(
                        u64::from(processed) + 1,
                        false,
                        rate,
                        n,
                        true,
                        false,
                        0,
                        0
                    ));
                }
                let mut block = 0;
                let mut played = 0_u64;
                loop {
                    block += 1;
                    processed += frames;
                    // The block in which it is first seen is not counted.
                    played += u64::from(if before == 0 && block == 1 { 0 } else { frames });
                    let muted = next.block(
                        u64::from(processed) + 1,
                        true,
                        rate,
                        frames,
                        true,
                        false,
                        0,
                        0,
                    );
                    let complete = played >= u64::from(4 * rate);
                    assert!(muted, "D final protection block is still clear: rate={rate} frames={frames} before={before} block={block}");
                    if complete {
                        assert!(!next.block(
                            u64::from(processed) + 2,
                            true,
                            rate,
                            frames,
                            true,
                            false,
                            0,
                            0
                        ));
                        break;
                    }
                }
            }
        }
    }
}

#[test]
fn n1735_existing_concurrent_post_holds_do_not_receive_a_late_owner_mark() {
    for rate in [44_100_u32, 48_000, 96_000, 192_000] {
        let owner = KirinPostHold::alone();
        let post_b = owner.successor();
        let post_c = owner.successor();
        // Establish identities before A acquires measurement ownership.
        for post in [&owner, &post_b, &post_c] {
            assert!(!post.block(1, true, rate, 512, false, false, 0, 0));
        }
        assert!(!owner.block(2, false, rate, 512, true, true, HELD, 7));
        for step in 0..100 {
            for post in [&post_b, &post_c] {
                assert!(!post.block(3 + step, true, rate, 512, false, false, 0, 0));
            }
            assert!(!owner.block(3 + step, false, rate, 512, true, true, HELD, 7));
        }
        // The scope of a later-created POST is not established by this test;
        // PROCESS is shared by the product, with replacement semantics.
        owner.press_now();
        assert!(!owner.block(200, true, rate, 512, false, false, 0, 7));
        for post in [&post_b, &post_c] {
            assert!(!post.block(200, true, rate, 512, false, false, 0, 0));
        }
    }
}

#[test]
fn n1735_b_tail_requires_last_quiet_second_but_not_when_playing() {
    for rate in [44_100_u32, 48_000, 96_000, 192_000] {
        let hold = KirinPostHold::alone();
        assert!(!hold.block(
            1,
            false,
            rate,
            1,
            true,
            true,
            release_word(i64::from(rate), false),
            7
        ));
        assert!(hold.block(2, false, rate, rate - 1, true, false, 0, 7));
        // Loud final single sample extends quiet protection by one second.
        assert!(hold.block(3, false, rate, 1, false, false, 0, 7));
        assert!(hold.block(4, false, rate, rate - 1, true, false, 0, 7));
        assert!(hold.block(5, false, rate, 1, true, false, 0, 7));
        assert!(!hold.block(6, false, rate, 1, true, false, 0, 7));
        let live = KirinPostHold::alone();
        assert!(!live.block(
            1,
            false,
            rate,
            1,
            true,
            true,
            release_word(i64::from(rate), false),
            7
        ));
        assert!(live.block(2, true, rate, rate - 1, false, false, 0, 7));
        assert!(live.block(3, true, rate, 1, false, false, 0, 7));
        assert!(!live.block(4, true, rate, 1, false, false, 0, 7));
    }
}

/// A block nobody could read: only its length, rate and transport are known.
fn unread(now_ns: u64, playing: bool, rate: u32, frames: u32) -> Block {
    Block {
        now_ns,
        playing,
        rate,
        frames,
        peak: f32::NAN,
        rising: false,
        muted: false,
        release: 0,
        action: 0,
        take: 0,
    }
}

/// 89: a block that nobody could read was not a quiet one.
#[test]
fn h757_an_unreadable_block_advances_the_time_but_never_the_quiet_second() {
    let h = KirinPostHold::alone();
    let word = release_word(48_000, false);
    assert!(!h.block(10, false, 48_000, 128, true, true, word, 1));
    for _ in 0..500 {
        assert_eq!(h.observe(&unread(30, false, 96_000, 4_097)), Verdict::Clear);
    }
    // Half a second at 48 k, then half at 96 k. The crossing block stays muted.
    for (rate, frames) in [(48_000, 24_000), (96_000, 47_999), (96_000, 1)] {
        assert!(h.block(40, false, rate, frames, true, false, 0, 1));
    }
    assert!(!h.block(50, false, 96_000, 4_097, true, false, 0, 1));
}

#[test]
fn soundsafe_08_an_unknown_rate_still_returns_the_output_but_never_early() {
    let h = KirinPostHold::alone();
    assert!(!h.block(10, false, 48_000, 128, true, true, HELD | STOPPED, 1));
    // Counted as 384 kHz, the highest rate: 4 s are 1 536 000 samples.
    for _ in 0..3_000 {
        assert_eq!(h.observe(&unread(20, true, 0, 512)), Verdict::Clear);
    }
    assert_eq!(h.observe(&unread(20, true, 0, 512)), Verdict::Pass);
}

#[test]
fn h757_r2_gone_pre_allows_new_post_only_after_four_playing_seconds() {
    for proven in [false, true] {
        let old = KirinPostHold::alone();
        assert!(!old.block(10, false, 48_000, 480, true, true, HELD, 7));
        let new = old.successor();
        assert_eq!(proven && new.prove(7), proven);
        drop(old);
        for i in 0..401 {
            let block = unread(20 + i * 10_000_000, true, 48_000, 480);
            assert_eq!(new.observe(&block), Verdict::Clear);
        }
        let last = new.observe(&unread(4_010_000_030, true, 48_000, 480));
        assert_eq!(last == Verdict::Pass, proven);
    }
}

#[test]
fn h757_r2_same_post_keeps_its_own_mark_after_its_lease_is_gone() {
    let h = KirinPostHold::alone();
    assert!(!h.block(10, false, 48_000, 480, true, true, HELD, 7));
    assert_eq!(h.inherited(), HELD); // its command's own mute, nothing proven
    h.end_bridge(); // control thread: the old lease retired
    assert_eq!(h.observe(&unread(20, true, 48_000, 480)), Verdict::Clear);
    assert_eq!(h.inherited(), HELD);
    assert!(h.prove(7));
    assert_eq!(h.inherited(), HELD | STOPPED);
    for i in 0..401 {
        let block = unread(30 + i * 10_000_000, true, 48_000, 480);
        assert_eq!(h.observe(&block), Verdict::Clear);
    }
    let block = unread(4_010_000_040, true, 48_000, 480);
    assert_eq!(h.observe(&block), Verdict::Pass);
}
