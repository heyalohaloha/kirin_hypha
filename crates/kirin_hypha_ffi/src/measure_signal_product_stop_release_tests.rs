//! After a run stops, for any reason, time alone never returns POST: one press,
//! or the DAW playing for 4 s in all once PRE is known to have stopped, does. A completed take
//! keeps the speakers muted for the whole protection time even when its command
//! released early.
use super::super::super::super::native::kirin_hypha_signal_pre_rt_invalidate;
use super::super::super::native::{
    kirin_hypha_signal_trial_may_release, kirin_hypha_signal_trial_stop,
    kirin_hypha_signal_trial_user_stop,
};
use super::*;
use std::cell::Cell as Flag;
use std::rc::Rc;

const RATE: f64 = 48_000.0;

/// The chain between PRE and POST: straight, plus one delayed copy that exists
/// only for input fed while `on` is set.
fn late(seconds: f64, on: Rc<Flag<bool>>) -> window::Fx {
    let mut line: VecDeque<[f32; 2]> =
        std::iter::repeat_n([0.0; 2], (seconds * RATE) as usize).collect();
    Box::new(move |x| {
        let back = line.pop_front().unwrap();
        line.push_back(if on.get() { x } else { [0.0; 2] });
        [x[0] + back[0] * 0.1, x[1] + back[1] * 0.1]
    })
}

#[derive(Clone, Copy, PartialEq)]
enum Halt {
    User,
    Withdrawn,    // monitoring, leak or route change
    PreGone(f64), // PRE no longer answers; ProductPair retires it so many seconds later
}

/// Stops while PRE is emitting: in the first safety pilot (no earlier take) or
/// in the first body take. Keeps running for `seconds` and returns when POST
/// first passed audio, if it did.
fn stopped(
    row: Row,
    body: bool,
    halt: Halt,
    seconds: f64,
    mut input: impl FnMut(&mut Daw, f64),
    chain: Option<window::Fx>,
) -> (Option<f64>, f32) {
    let (restored, daw) = stopped_daw(row, body, halt, seconds, &mut input, chain);
    (restored, daw.speaker.heard)
}

/// A take whose test sound is already playing and whose POST already mutes.
fn sounding(
    row: Row,
    body: bool,
    chain: Option<window::Fx>,
) -> (Daw, Box<KirinSignalTrialOwner>, Prepared) {
    let mut daw = Daw::new();
    if stopped_pair(row) {
        daw.render = 0;
    }
    let (mut owner, at) = if body {
        let (owner, at, _) = ladder_into_body(&mut daw, spec(row), 1, None);
        (owner, at)
    } else {
        let at = spec(row);
        let mut why = 0;
        (prepare(&at, 0, 1, None, None, &mut why).unwrap(), at)
    };
    // The late path exists only from the take that is stopped.
    daw.fx = chain;
    daw.captured = 0;
    daw.emitted_peak = 0.0;
    daw.speaker.heard = 0.0;
    let mut pressed = body;
    for _ in 0..3_000 {
        daw.block(&mut *owner, &at);
        if !pressed {
            pressed = unsafe { kirin_hypha_signal_trial_start(&mut *owner, 1, 2_000) == 1 };
        }
        if daw.emitted_peak > 0.0 {
            break;
        }
    }
    assert!(daw.emitted_peak > 0.0 && daw.last.1 == 1);
    (daw, owner, at)
}

fn stopped_daw(
    row: Row,
    body: bool,
    halt: Halt,
    seconds: f64,
    input: &mut dyn FnMut(&mut Daw, f64),
    chain: Option<window::Fx>,
) -> (Option<f64>, Daw) {
    let (mut daw, mut owner, at) = sounding(row, body, chain);
    match halt {
        Halt::User => unsafe { kirin_hypha_signal_trial_user_stop(&mut *owner) },
        Halt::Withdrawn => unsafe { kirin_hypha_signal_trial_stop(&mut *owner) },
        Halt::PreGone(_) => {
            daw.pre_suspended = true;
            unsafe { kirin_hypha_signal_trial_stop(&mut *owner) }
        }
    }
    let mut retire_at = match halt {
        Halt::PreGone(after) => after,
        _ => f64::INFINITY,
    };
    daw.end_action();
    let from = daw.render;
    let mut restored = None;
    loop {
        let after = (daw.render - from) as f64 / RATE;
        if after > seconds {
            return (restored, daw);
        }
        input(&mut daw, after);
        if after >= retire_at {
            retire_at = f64::INFINITY;
            unsafe { kirin_hypha_signal_pre_rt_invalidate(kirin_hypha_signal_trial_pre(&*owner)) };
        }
        if std::mem::take(&mut daw.press) {
            assert_eq!(unsafe { kirin_hypha_signal_trial_may_release(&*owner) }, 1);
            daw.speaker.press();
        }
        daw.block(&mut *owner, &at);
        assert_eq!(daw.last.0, 0, "PRE must stay silent after Stop");
        if !daw.speaker.muted {
            restored.get_or_insert(after);
        }
    }
}

#[test]
fn after_a_user_stop_a_late_return_never_passes_with_or_without_an_earlier_take() {
    for row in [LOGIC_AU, WINDOWS[0], WINDOWS[2]] {
        for body in [false, true] {
            let on = Rc::new(Flag::new(true));
            let chain = Some(late(5.0, on));
            let (after, heard) = stopped(row, body, Halt::User, 12.0, |_, _| {}, chain);
            assert_eq!((after, heard), (None, 0.0), "body {body}");
        }
    }
}

#[test]
fn playing_returns_the_output_after_any_stop_but_never_before_four_seconds() {
    let play = |daw: &mut Daw, after: f64| daw.speaker.playing = after > 0.5;
    for row in [LOGIC_AU, WINDOWS[0], WINDOWS[2]] {
        for body in [false, true] {
            for (halt, from) in [
                (Halt::User, 4.5), // playing begins 0.5 s after the stop
                (Halt::Withdrawn, 4.5),
                (Halt::PreGone(1.0), 5.0), // counted from when PRE is known to be silent
            ] {
                let (after, heard) = stopped(row, body, halt, 7.0, play, None);
                let after = after.expect("playing must return POST");
                assert!((from..from + 0.3).contains(&after), "{after:.2} s");
                assert_eq!(heard, 0.0);
            }
        }
    }
}

// PRE is still there and its callback has not answered the stop: nobody knows
// yet that the test sound has ended, so playing alone must not open POST.
#[test]
fn playing_never_returns_the_output_while_pre_is_not_known_to_be_silent() {
    let play = |daw: &mut Daw, _: f64| daw.speaker.playing = true;
    let never = Halt::PreGone(f64::INFINITY);
    let (after, _) = stopped(LOGIC_AU, true, never, 12.0, play, None);
    assert_eq!(after, None);
}

// Music starts right after the last sample of PRE and covers the quiet that the
// ordinary release waits for.
#[test]
fn music_right_after_a_take_does_not_keep_the_output_muted() {
    for row in [LOGIC_AU, WINDOWS[0]] {
        let mut daw = Daw::new();
        if stopped_pair(row) {
            daw.render = 0;
        }
        let (mut owner, at, _) = ladder_into_body(&mut daw, spec(row), 1, None);
        let music = Rc::new(Flag::new(false));
        let on = Rc::clone(&music);
        daw.fx = Some(Box::new(move |x| {
            let level = if on.get() { 0.2 } else { 0.0 };
            [x[0] + level, x[1] + level]
        }));
        daw.captured = 0;
        let (mut sounded, mut ended) = (false, 0);
        for _ in 0..3_000 {
            daw.block(&mut *owner, &at);
            sounded |= daw.last.0 > 0;
            ended = if sounded && daw.last.0 == 0 {
                ended + 1
            } else {
                0
            };
            if ended == 5 {
                break;
            }
        }
        assert_eq!(ended, 5);
        music.set(true);
        daw.speaker.playing = true;
        let from = daw.render;
        let mut after = None;
        while after.is_none() && daw.render - from < 12 * 48_000 {
            daw.block(&mut *owner, &at);
            assert_eq!(daw.last.0, 0);
            if !daw.speaker.muted {
                after = Some((daw.render - from) as f64 / RATE);
            }
        }
        let after = after.expect("the music must be heard again");
        assert!(after < 8.0, "{after:.2} s");
    }
}

#[test]
fn one_press_returns_the_output_at_once() {
    for halt in [Halt::User, Halt::Withdrawn] {
        let mut sent = false;
        let press = |daw: &mut Daw, after: f64| {
            if after > 0.5 && !std::mem::replace(&mut sent, true) {
                daw.press = true;
            }
        };
        let (after, heard) = stopped(LOGIC_AU, true, halt, 2.0, press, None);
        let after = after.expect("one press must return POST");
        assert!((0.5..0.6).contains(&after), "{after:.2} s");
        assert_eq!(heard, 0.0);
    }
}

#[test]
fn a_withdrawal_that_is_not_the_users_stop_stays_muted() {
    let (after, heard) = stopped(LOGIC_AU, true, Halt::Withdrawn, 10.0, |_, _| {}, None);
    assert_eq!((after, heard), (None, 0.0));
}

/// A whole SIGNAL body. `chain` is what sits between PRE and POST during the
/// body; `last` is switched on for its last repeat only. Returns the loudest
/// sample that reached the speakers from the first body sample to 8 s after
/// the last take, and whether POST passed audio again by then.
fn signal_run(row: Row, chain: Option<window::Fx>, last: Option<Rc<Flag<bool>>>) -> (f32, bool) {
    signal_run_replacing(row, chain, last, false, false)
}

fn signal_run_replacing(
    row: Row,
    chain: Option<window::Fx>,
    last: Option<Rc<Flag<bool>>>,
    replace: bool,
    direct: bool, // PRE is wired straight into POST: no delay, no tail
) -> (f32, bool) {
    use kirin_measure::measure_auto_inventory::session::{Cell, Family};
    let at = spec(row);
    let (program, _) = auto::Journey::compile(
        &at,
        -18.0,
        at.pair.run,
        NonZeroU64::new(at.pair.plan).unwrap(),
        48_000,
        Cell::Single(Family::Sync),
        false,
        false,
    )
    .unwrap();
    let mut daw = Daw::new();
    if stopped_pair(row) {
        daw.render = 0;
    }
    if direct {
        daw.chain.clear();
    }
    let (mut owner, mut at, _) = ladder_into_body(&mut daw, at, 0, Some(program));
    if chain.is_some() {
        daw.fx = chain;
    }
    daw.speaker.heard = 0.0;
    for take in 0..3 {
        if let Some(on) = &last {
            on.set(take == 2);
        }
        daw.take(&mut owner, &at, None);
        let next = successor(&at);
        match next_stage(&mut owner, &next, WitnessObservation::Unobserved) {
            Some(following) => {
                // The endpoint reaches the next publication only later.
                daw.gap(row.frames, 0.3);
                owner = following;
                at = next;
            }
            None => {
                assert_eq!(take, 2, "SIGNAL ended early");
                break;
            }
        }
    }
    assert!(matches!(
        owner.product.as_ref().unwrap().phase.schedule,
        Schedule::Finished(_)
    ));
    daw.end_action();
    if replace {
        // This command has said its end and how much of the measured delay was left.
        // The new POST waits for all of that itself, and for the quiet second in the
        // same input, as the old one would have. (Replaced before that end: below.)
        daw.replace_post();
        daw.gap(row.frames, 0.5);
        assert!(daw.speaker.muted, "the late return is still on its way");
    }
    daw.gap(row.frames, 8.0);
    (daw.speaker.heard, !daw.speaker.muted)
}

#[test]
fn a_return_only_in_the_last_repeat_never_reaches_the_speakers() {
    for row in [LOGIC_AU, WINDOWS[0]] {
        for seconds in [1.6, 1.9] {
            let on = Rc::new(Flag::new(false));
            let got = signal_run(row, Some(late(seconds, Rc::clone(&on))), Some(on));
            assert_eq!(got, (0.0, true), "{seconds} s");
        }
    }
}

#[test]
fn reverb_and_a_dry_chain_return_the_output_without_any_test_sound() {
    for row in [LOGIC_AU, WINDOWS[0]] {
        assert_eq!(signal_run(row, None, None), (0.0, true));
        // A reverb tail never becomes exactly zero; the product's quiet limit judges it.
        let (heard, restored) = signal_run(row, Some(window::reverb()), None);
        assert!(heard < 1.0e-5 && restored, "{heard} {restored}");
    }
}

#[test]
fn a_post_replaced_during_the_last_mute_does_not_pass_a_late_return() {
    for row in [LOGIC_AU, WINDOWS[0]] {
        let on = Rc::new(Flag::new(false));
        let got = signal_run_replacing(row, Some(late(1.5, Rc::clone(&on))), Some(on), true, false);
        assert_eq!(got, (0.0, true));
    }
}

/// The stopped POST is replaced 0.5 s after the Stop, while it is still muted.
fn replaced(halt: Halt, chain: Option<window::Fx>) -> Daw {
    let (after, mut daw) = stopped_daw(LOGIC_AU, true, halt, 0.5, &mut |_, _| {}, chain);
    assert_eq!(after, None);
    daw.replace_post();
    daw
}

#[test]
fn a_post_replaced_after_a_stop_stays_muted_past_a_return_at_six_seconds() {
    for halt in [Halt::User, Halt::Withdrawn] {
        let on = Rc::new(Flag::new(true));
        let mut daw = replaced(halt, Some(late(6.0, on)));
        daw.gap(LOGIC_AU.frames, 12.0);
        assert_eq!((daw.speaker.muted, daw.speaker.heard), (true, 0.0));
    }
}

#[test]
fn a_replaced_post_returns_by_playing_or_by_one_press() {
    let mut daw = replaced(Halt::User, None);
    daw.speaker.playing = true;
    daw.gap(LOGIC_AU.frames, 3.8);
    assert!(daw.speaker.muted, "not before 4 s");
    daw.gap(LOGIC_AU.frames, 0.5);
    assert!(!daw.speaker.muted);
    let mut daw = replaced(Halt::User, None);
    daw.speaker.press();
    daw.gap(LOGIC_AU.frames, 0.1);
    assert!(!daw.speaker.muted);
}

// The original could only be pressed; a user who never opens the window of the
// new POST must still get sound back.
#[test]
fn a_post_replacing_a_withdrawn_one_returns_by_playing() {
    let mut daw = replaced(Halt::Withdrawn, None);
    daw.speaker.playing = true;
    daw.gap(LOGIC_AU.frames, 3.8);
    assert!(daw.speaker.muted, "not before 4 s");
    daw.gap(LOGIC_AU.frames, 0.5);
    assert!(!daw.speaker.muted);
}

#[test]
fn a_post_replacing_a_withdrawn_one_stays_muted_before_playing() {
    let mut daw = replaced(Halt::Withdrawn, None);
    daw.gap(LOGIC_AU.frames, 12.0);
    assert_eq!((daw.speaker.muted, daw.speaker.heard), (true, 0.0));
}

#[test]
fn a_post_registered_after_the_first_one_returned_is_not_muted() {
    let mut sent = false;
    let mut press = |daw: &mut Daw, after: f64| {
        if after > 0.5 && !std::mem::replace(&mut sent, true) {
            daw.press = true;
        }
    };
    let (after, mut daw) = stopped_daw(LOGIC_AU, true, Halt::User, 1.0, &mut press, None);
    assert!(after.is_some());
    daw.replace_post();
    daw.gap(LOGIC_AU.frames, 0.1);
    assert!(!daw.speaker.muted);
}

#[test]
fn a_completed_take_with_no_delay_and_no_tail_returns_by_itself() {
    let got = signal_run_replacing(LOGIC_AU, None, None, false, true);
    assert_eq!(got, (0.0, true));
}

#[test]
fn n1735_user_stop_without_delay_exact_first_playback_boundary() {
    for row in [LOGIC_AU, WINDOWS[0], WINDOWS[1]] {
        for play_at in [0.0_f64, 1.0, 4.5] {
            let (returned, _) = stopped(
                row,
                false,
                Halt::User,
                9.0,
                |daw, after| daw.speaker.playing = after >= play_at,
                None,
            );
            let n = row.frames as u64;
            // 数えるのは、PRE の停止が分かった後に再生した時間だけ。4 秒が満ちる block は
            // まだ消音で、その次の block から鳴る。停止の証拠は、ボタンの次の block（1）の
            // 前に POST へ届いている。証拠を初めて見る block 1 は、証拠より前に始まって
            // いたかもしれないので数えない。だから早くても block 2 から数える。
            let counted_from = ((play_at * RATE) as u64).div_ceil(n).max(2);
            let expected = (counted_from + 192_000_u64.div_ceil(n)) * n;
            let observed = (returned.expect("C user-stop must restore") * RATE).round() as u64;
            assert_eq!(
                observed, expected,
                "C first callback sample offset row={} buffer={} play_at={play_at}",
                row.executable, row.frames
            );
        }
    }
}

// Native Rust release-only port; no PCM pointers or native devices. The source
// is registered via this existing test module, and runs on a permitted builder.
#[test]
fn invalid_post_blocks_count_only_played_time_with_pre_stop_proof() {
    for proof in [false, true] {
        for playing in [false, true] {
            let (mut daw, mut owner, _) = sounding(LOGIC_AU, true, None);
            let raw = &mut *owner as *mut KirinSignalTrialOwner;
            // While the take is alive and PRE may sound, a press is refused.
            assert_eq!(unsafe { kirin_hypha_signal_trial_may_release(raw) }, 0);
            unsafe { kirin_hypha_signal_trial_stop(raw) };
            assert_eq!(unsafe { kirin_hypha_signal_trial_may_release(raw) }, 1);
            if proof {
                unsafe {
                    kirin_hypha_signal_pre_rt_invalidate(kirin_hypha_signal_trial_pre(raw));
                    // The control thread hands the PRE's receipt to POST.
                    kirin_hypha_signal_trial_service(raw);
                }
            }
            daw.speaker.playing = playing;
            let mut ns = 0u64;
            let mut released = false;
            for i in 0..160 {
                let rate = if i < 24 { 48_000 } else { 96_000 };
                let frames = if i % 2 == 0 { 4097 } else { 1024 };
                if !daw.unreadable(raw, rate, frames) {
                    assert!(proof && playing && ns >= 4_000_000_000);
                    released = true;
                    break;
                }
                ns += u64::from(frames) * 1_000_000_000 / u64::from(rate);
            }
            assert_eq!(released, proof && playing);
            if !released {
                daw.speaker.press();
                assert!(!daw.unreadable(raw, 96_000, 4097));
            }
        }
    }
}
