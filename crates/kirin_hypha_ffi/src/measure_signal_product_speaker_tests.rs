//! What reaches the speakers: the command's mute plus the endpoint hold, run
//! as the native POST endpoint runs them, also between two takes. Everything
//! goes through the functions that C++ calls, in its order. Nothing here makes
//! up for a step the product does not take: a take that never had its place
//! reserved mutes nothing after its command.
use super::super::super::super::hold::{
    kirin_hypha_post_hold_block, kirin_hypha_post_hold_create, kirin_hypha_post_hold_destroy,
    kirin_hypha_post_hold_end_bridge, kirin_hypha_post_hold_note_seen,
    kirin_hypha_post_hold_release, kirin_hypha_post_hold_starts_block, KirinPostHold,
};
use super::super::super::super::native::{
    kirin_hypha_signal_post_rt_end, kirin_hypha_signal_post_rt_release_only,
    kirin_hypha_signal_post_rt_released,
};
use super::*;

/// One measurement's user action, as the POST registry numbers it.
const ACTION: u64 = 7;

pub(super) struct Speaker {
    hold: *mut KirinPostHold,
    /// The published run, as the product names it to the hold; 0 between two.
    run: u64,
    /// The time of its last callback.
    ns: u64,
    /// Frames until a return is back at its full level, as `PostReturnFade`.
    rise: u32,
    /// Loudest sample the ordinary output received; only test sound exists here.
    pub(super) heard: f32,
    pub(super) muted: bool,
    pub(super) playing: bool,
}
impl Default for Speaker {
    fn default() -> Self {
        Self::created(0)
    }
}
impl Drop for Speaker {
    fn drop(&mut self) {
        unsafe { kirin_hypha_post_hold_destroy(self.hold, self.ns) };
    }
}

/// One callback's plain facts, without the command's.
struct Heard {
    ns: u64,
    rate: u32,
    frames: u32,
    /// Not a number if there was no input to read.
    peak: f32,
}

impl Speaker {
    fn created(ns: u64) -> Self {
        Self {
            hold: kirin_hypha_post_hold_create(ns),
            run: 0,
            ns,
            rise: 0,
            heard: 0.0,
            muted: false,
            playing: false,
        }
    }

    pub(super) fn press(&self) {
        unsafe {
            kirin_hypha_post_hold_note_seen(self.hold);
            kirin_hypha_post_hold_release(self.hold);
        }
    }

    fn action(&self) -> u64 {
        ACTION * u64::from(self.run != 0)
    }

    /// Before the command sees the block. True if that command ends there.
    fn starts(&mut self, ns: u64, frames: u32) -> bool {
        self.ns = ns;
        let (playing, action) = (u8::from(self.playing), self.action());
        unsafe {
            kirin_hypha_post_hold_starts_block(self.hold, ns, playing, frames, action, self.run)
                != 0
        }
    }

    /// The rest of the block, once its command has spoken.
    fn hears(&mut self, block: &Heard, (muted, release): (bool, u32)) {
        let verdict = unsafe {
            kirin_hypha_post_hold_block(
                self.hold,
                block.ns,
                u8::from(self.playing),
                block.rate,
                block.frames,
                block.peak,
                u8::from(self.rise != 0),
                u8::from(muted),
                release,
                self.action(),
                self.run,
            )
        };
        self.muted = muted || verdict == 1;
        if self.muted || verdict == 2 {
            self.rise = block.rate / 50;
        }
        if !self.muted {
            self.rise = self.rise.saturating_sub(block.frames);
        }
    }

    fn block(&mut self, at: &Heard, out: (bool, u32), left: &[f32], right: &[f32]) {
        self.hears(at, out);
        if !self.muted {
            self.heard = left
                .iter()
                .chain(right)
                .fold(self.heard, |peak, x| peak.max(x.abs()));
        }
    }
}

fn loudest(input: &[f32]) -> f32 {
    input.iter().fold(0.0, |peak, x| peak.max(x.abs()))
}

impl Daw {
    /// The endpoint asks its hold before the command sees the block.
    pub(super) fn starts_block(
        &mut self,
        owner: *mut KirinSignalTrialOwner,
        run: u64,
        frames: u32,
    ) {
        self.speaker.run = run;
        if self.speaker.starts(self.ns, frames) {
            unsafe { kirin_hypha_signal_post_rt_end(kirin_hypha_signal_trial_post(owner)) };
        }
    }

    /// A block whose audio nobody can read. True while it is cleared.
    pub(super) fn unreadable(
        &mut self,
        owner: *mut KirinSignalTrialOwner,
        rate: u32,
        frames: u32,
    ) -> bool {
        self.starts_block(owner, self.speaker.run, frames);
        let out = unsafe {
            let post = kirin_hypha_signal_trial_post(owner);
            let status = kirin_hypha_signal_post_rt_release_only(post, frames);
            (status != 0, kirin_hypha_signal_post_rt_released(post))
        };
        let (ns, peak) = (self.ns, f32::NAN);
        self.speaker.hears(
            &Heard {
                ns,
                rate,
                frames,
                peak,
            },
            out,
        );
        self.speaker.muted
    }

    pub(super) fn hear(
        &mut self,
        owner: *mut KirinSignalTrialOwner,
        input: &[f32],
        status: u8,
        left: &mut [f32],
        right: &mut [f32],
    ) {
        let release = unsafe {
            // The control thread may come in at any point: also between the
            // command and the hold of one and the same block.
            if self.render / left.len() as i64 % 2 == 0 {
                kirin_hypha_signal_trial_service(owner);
            }
            kirin_hypha_signal_post_rt_released(kirin_hypha_signal_trial_post(owner))
        };
        let at = self.facts(input, left.len());
        self.speaker
            .block(&at, (status & 3 != 0, release), left, right);
    }

    fn facts(&self, input: &[f32], frames: usize) -> Heard {
        Heard {
            ns: self.ns,
            rate: daw_rate(),
            frames: frames as u32,
            peak: loudest(input),
        }
    }

    /// Callbacks while no trial is published: between two takes, or after the
    /// last one. PRE emits nothing; the chain keeps delivering.
    pub(super) fn gap(&mut self, frames: usize, seconds: f64) {
        let rate = u64::from(daw_rate());
        for _ in 0..(seconds * rate as f64 / frames as f64).ceil() as usize {
            for _ in 0..frames {
                let frame = self.fx.as_mut().map_or([0.0; 2], |fx| fx([0.0; 2]));
                self.chain.extend(frame);
            }
            let input: Vec<f32> = self.chain.drain(..frames * 2).collect();
            let left: Vec<f32> = input.iter().step_by(2).copied().collect();
            let right: Vec<f32> = input.iter().skip(1).step_by(2).copied().collect();
            let run = std::mem::take(&mut self.speaker.run);
            let at = self.facts(&input, frames);
            self.speaker.block(&at, (false, 0), &left, &right);
            self.speaker.run = run;
            self.ns += frames as u64 * 1_000_000_000 / rate;
            self.render += frames as i64;
        }
    }

    /// No successor exists: the endpoint's next service finds no publication.
    pub(super) fn end_action(&mut self) {
        unsafe { kirin_hypha_post_hold_end_bridge(self.speaker.hold) };
    }

    /// POST is replaced by a new instance of the same process.
    pub(super) fn replace_post(&mut self) {
        let mut new = Speaker::created(self.ns);
        let old = &mut self.speaker;
        old.ns = self.ns;
        (new.run, new.heard, new.playing) = (old.run, old.heard, old.playing);
        self.speaker = new;
    }
}
