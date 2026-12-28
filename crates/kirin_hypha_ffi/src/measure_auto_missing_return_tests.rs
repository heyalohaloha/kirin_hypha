//! A channel whose test sound never comes back ends the take as soon as the
//! whole capture is read, and changes nothing about when POST is let go.
use super::*;
use crate::measure_display_ffi::signal_rt_port::trial::native::{
    kirin_hypha_signal_trial_end_cause, kirin_hypha_signal_trial_missing_return,
};

const NOT_RETURNED: u8 = 50;
/// The take's own limit on the screen is 23 s; the capture is closed well before.
const SOON: usize = 6 * 48_000;

struct Take {
    daw: Daw,
    owner: Box<KirinSignalTrialOwner>,
    at: Prepared,
}

impl Take {
    fn run(&mut self, frames: usize) {
        let raw = &mut *self.owner as *mut KirinSignalTrialOwner;
        for _ in 0..frames / self.at.pair.pre.host.frames as usize {
            self.daw.block(raw, &self.at);
        }
    }
    /// (why it ended, which channels, POST's output muted)
    fn state(&self) -> (u8, u8, bool) {
        // SAFETY: the test owns this stage.
        unsafe {
            (
                kirin_hypha_signal_trial_end_cause(&*self.owner),
                kirin_hypha_signal_trial_missing_return(&*self.owner),
                self.daw.speaker.muted,
            )
        }
    }
}

fn take(seed: u64, fx: window::Fx) -> Take {
    let row = CUBASE_WIN;
    let mut daw = daw(row);
    daw.fx = Some(fx);
    let mut at = at(row, &format!("{seed:08x}"), seed);
    at.pair.pre.host.rate = 48_000;
    at.pair.post.host.rate = 48_000;
    let mut why = 0;
    let mut owner = prepare(&at, 0, 1, None, None, &mut why).expect("first stage");
    let raw = &mut *owner as *mut KirinSignalTrialOwner;
    let pressed = (0..2_000).any(|_| {
        daw.block(raw, &at);
        // SAFETY: the test owns this stage.
        unsafe { kirin_hypha_signal_trial_start(raw, 1, 2_000) == 1 }
    });
    assert!(pressed, "the press was accepted");
    Take { daw, owner, at }
}

fn missing(seed: u64, fx: window::Fx, channels: u8) {
    let mut take = take(seed, fx);
    take.run(SOON);
    assert_eq!(take.state(), (NOT_RETURNED, channels, true));
    // Ending early releases nothing: stopped, it stays muted, however long.
    take.run(30 * 48_000);
    assert_eq!(take.state(), (NOT_RETURNED, channels, true));
    // Playing the DAW is what returns the output, as before.
    take.daw.speaker.playing = true;
    take.run(6 * 48_000);
    assert!(!take.state().2, "playing returns the output");
}

#[test]
fn both_lanes_silent_ends_the_take_and_stays_muted() {
    missing(310_001, Box::new(|_| [0.0, 0.0]), 3);
}

#[test]
fn a_silent_right_lane_ends_the_take_and_stays_muted() {
    missing(310_002, Box::new(|[l, _]| [l, 0.0]), 2);
}

#[test]
fn a_silent_left_lane_ends_the_take_and_stays_muted() {
    missing(310_003, Box::new(|[_, r]| [0.0, r]), 1);
}

/// The latest return the capture can still hold is a normal plug-in: not ended.
#[test]
fn a_plugin_delayed_to_the_limit_is_not_ended_early() {
    let late = LATEST;
    let mut line = std::collections::VecDeque::from(vec![[0.0f32; 2]; late]);
    let mut take = take(
        310_004,
        Box::new(move |frame| {
            line.push_back(frame);
            line.pop_front().unwrap()
        }),
    );
    take.run(SOON);
    let (why, channels, _) = take.state();
    assert_eq!((why, channels), (0, 0), "{late}");
    let next = successor(&take.at);
    let following = next_stage(&mut take.owner, &next, WitnessObservation::Unobserved);
    assert!(following.is_some(), "{late}: the ladder goes on");
}

/// 1.98 s at 48 kHz; the capture keeps 2 s past the test sound.
const LATEST: usize = 95_000;
