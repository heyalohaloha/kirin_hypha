// Creation order, not callback order. These tests exercise the real endpoint hold state,
// whose production FFI constructor shares the same Guard as successor().
use super::*;

const RATE: u32 = 48_000;
const N: u32 = 480;
const AT: u64 = 1_000_000_000;
const LONG: u64 = 5_000_000_000;

#[test]
fn n1735_d1_preexisting_post_first_callback_after_mark_never_inherits() {
    let owner = KirinPostHold::alone();
    // Three other tracks in this project and one other project are represented
    // by preexisting independent holds. The hold ABI itself has no project id.
    let peers = [
        owner.successor(),
        owner.successor(),
        owner.successor(),
        owner.successor(),
    ];
    assert!(!owner.block(AT, false, RATE, N, true, true, HELD, 1));
    for (i, peer) in peers.iter().enumerate() {
        for k in 0..405 {
            assert!(
                !peer.block(AT + 1 + k * 10_000_000, true, RATE, N, false, false, 0, 0),
                "D1 endpoint={i} callback={k} must pass original PCM"
            );
            assert_eq!(peer.inherited(), 0);
        }
    }
}

#[test]
fn n1735_d2_created_during_mark_keeps_four_seconds_after_owner_destroyed() {
    let owner = KirinPostHold::alone();
    assert!(!owner.block(AT, false, RATE, N, true, true, 0, 1));
    let newer = owner.successor();
    // A later part of the same mute must not expand the creation cutoff.
    assert!(!owner.block(
        AT + 10_000_000,
        false,
        RATE,
        N,
        true,
        true,
        HELD | STOPPED,
        1
    ));
    drop(owner);
    for k in 0..401 {
        // The first one sees it, 400 count; the last of them is still muted.
        assert!(
            newer.block(
                AT + 20_000_000 + k * 10_000_000,
                true,
                RATE,
                N,
                false,
                false,
                0,
                0
            ),
            "D2 callback={k}"
        );
    }
    assert!(!newer.block(AT + 4_030_000_000, true, RATE, N, false, false, 0, 0));
    assert_eq!(newer.inherited(), 0);
}

#[test]
fn n1735_d3_released_mark_never_adopts_and_next_mark_uses_new_cutoff() {
    let owner = KirinPostHold::alone();
    // A mark without any evidence never ends by time (it once had 5 s).
    assert!(!owner.block(AT, false, RATE, N, true, true, 0, 1));
    let waiting = owner.successor();
    assert!(waiting.block(AT + LONG, true, RATE, N, false, false, 0, 0));
    owner.press_now();
    assert!(!owner.block(AT + LONG + 1, true, RATE, N, true, false, 0, 1));
    // The press on its owner opened it for this POST too.
    assert!(!waiting.block(AT + LONG + 3, true, RATE, N, false, false, 0, 0));
    let released = owner.successor();
    assert!(!released.block(AT + LONG + 2, true, RATE, N, false, false, 0, 0));
    // A second owner leaves a fresh mark. The earlier uncalled endpoint is
    // older than this mark even though it was new during the previous mark.
    let second = owner.successor();
    let old_peer = owner.successor();
    assert!(!second.block(AT + LONG + 3, false, RATE, N, true, true, HELD, 2));
    assert!(!old_peer.block(AT + LONG + 4, true, RATE, N, false, false, 0, 0));
    let replacement = second.successor();
    assert!(replacement.block(AT + LONG + 5, true, RATE, N, false, false, 0, 0));
    replacement.press_now();
    assert!(!replacement.block(AT + LONG + 6, true, RATE, N, false, false, 0, 0));
}

#[test]
fn n1735_d4_held_mark_outlives_its_deadline_for_a_newer_post() {
    for press in [false, true] {
        let owner = KirinPostHold::alone();
        assert!(!owner.block(AT, false, RATE, N, true, true, HELD, 1));
        let keeper = owner.successor(); // never runs; only lends the shared handoff
        drop(owner);
        let later = AT + 2 * LONG;
        let newer = keeper.successor();
        assert!(
            newer.block(later, false, RATE, N, false, false, 0, 0),
            "D4 HELD never ends by time"
        );
        if press {
            newer.press_now();
            assert!(
                !newer.block(later + 10_000_000, true, RATE, N, false, false, 0, 0),
                "D4 press"
            );
            continue;
        }
        for k in 1..=500 {
            assert!(
                newer.block(later + k * 10_000_000, true, RATE, N, false, false, 0, 0),
                "D4 no PRE-stop receipt, callback={k}"
            );
        }
        newer.press_now();
        assert!(!newer.block(later + 5_010_000_000, true, RATE, N, false, false, 0, 0));
    }
}
