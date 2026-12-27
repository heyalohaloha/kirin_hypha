//! U04's stage policy only. This module cannot generate or write audio.
use crate::measure_probe_gate::{Route, Withhold};
use std::sync::atomic::{AtomicU64, Ordering};

static NEXT_PREPARATION: AtomicU64 = AtomicU64::new(0);

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct Trial {
    pub(crate) preparation: u64,
    pub route: Route,
    pub ordinal: u8,
    pub peak_cdbfs: i16,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct VerdictEvidence {
    pub trial: Trial,
    /// None means there was no usable independent observation of the pair.
    pub reached_exact_post: Option<bool>,
    /// Some(false) requires an independent, actually observed quiet witness.
    /// Missing, disconnected, or unreadable observation is None.
    pub heard_by_other_instance: Option<bool>,
    pub peak_gain_db: Option<f32>,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Trip {
    NoPath,
    Leak,
    GainTooHigh,
    StateUnknown,
    Interrupted,
    Withheld(Withhold),
}

/// Wire values are shared with signal/ProductSignalApi.h. Only structural
/// absence is Unobserved. Dropped reports and unknown tags fail closed.
#[repr(u8)]
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum WitnessObservation {
    Unobserved = 0,
    Quiet = 1,
    Heard = 2,
    Invalid = 3,
    /// Present and live, but with no common sample axis. Negative input
    /// does not prove silence. A detected signal always maps to Heard.
    Unsynchronised = 4,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum RouteReview {
    RequirePress,
    VerifiedRepeat,
    Stop(Trip),
}

impl WitnessObservation {
    pub fn from_wire(tag: u8) -> Self {
        match tag {
            0 => Self::Unobserved,
            1 => Self::Quiet,
            2 => Self::Heard,
            4 => Self::Unsynchronised,
            _ => Self::Invalid,
        }
    }

    /// This only classifies an existing pair, never issues a render permit.
    /// A repeat must additionally have an intact, consumed registry proof.
    /// Unknown topology at both ends is distinct from a known mismatch.
    pub fn review(self, pre: (u8, u64), post: (u8, u64), same_pair_repeat: bool) -> RouteReview {
        use RouteReview::{RequirePress, Stop, VerifiedRepeat};
        if self == Self::Heard {
            return Stop(Trip::Leak);
        }
        if self == Self::Invalid || pre != post {
            return Stop(Trip::StateUnknown);
        }
        match pre {
            (0, 0) | (1, 0) if matches!(self, Self::Unobserved | Self::Unsynchronised) => {
                RequirePress
            }
            (1, epoch) if epoch != 0 => {
                if same_pair_repeat {
                    VerifiedRepeat
                } else {
                    RequirePress
                }
            }
            _ => Stop(Trip::StateUnknown),
        }
    }

    /// Legacy returned-writer evidence is deliberately partial: only direct
    /// observation can prove a quiet interval. A press must never mint it.
    pub fn measured_leak(self) -> Option<bool> {
        match self {
            Self::Quiet => Some(false),
            Self::Heard => Some(true),
            Self::Unobserved | Self::Unsynchronised | Self::Invalid => None,
        }
    }
}

/// The last pilot before the user looks at the master meter. Everything up to
/// it is quiet (-60 and -40 dBFS); everything louder needs a second press.
const LOOK_AFTER: u8 = 2;
/// How far one explicit press reaches. The press is never replayable: each
/// adjacent step still needs the previous pilot's own verified return.
#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub enum Carry {
    /// First-time route. Press 1 covers the two quiet pilots. The user then
    /// looks at the master, and press 2 covers the louder pilots and the body.
    #[default]
    TwoPresses,
    /// One press covers all. Only where nobody has to look: the same pair with
    /// an intact, consumed registry proof, or a route whose own master Hypha
    /// has already proved the first pilot silent.
    Whole,
}

impl Carry {
    /// Whether the step after `ordinal` belongs to the press that covered it,
    /// even when the plan caps the third pilot at the same level.
    pub fn reaches_past(self, ordinal: u8, _limit_cdbfs: i16) -> bool {
        self == Self::Whole || ordinal != LOOK_AFTER
    }

    /// The exact pilots that carried an explicit press once `ordinal` has run.
    fn pressed_by(self, ordinal: u8, limit_cdbfs: i16) -> u16 {
        let looked = ordinal > LOOK_AFTER && !self.reaches_past(LOOK_AFTER, limit_cdbfs);
        (1 << 1) | (u16::from(looked) << (LOOK_AFTER + 1))
    }
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum StageState {
    AwaitingPress(Trial),
    Checking(Trial),
    Complete,
    Stopped(Trip),
}

#[derive(Debug)]
pub struct ProbeStages {
    limit_cdbfs: i16,
    state: StageState,
    last_press: u64,
    // One-use handoff for the next *already verified* adjacent step, not
    // another user action and not a qualification for a future preparation.
    successor: Option<(Trial, u64)>,
    completed_trial: Option<Trial>,
    single_repeat: bool,
    completed_repeat: Option<Trial>,
    product_observation: Option<WitnessObservation>,
    last_passed: Option<Trial>,
    // One bit per pilot ordinal that an explicit press started. An adjacent
    // step sets no bit, so a mixed history can never pass for a whole one.
    pressed: u16,
    body_claimed: bool,
}

impl ProbeStages {
    /// Reserve a new preparation identity off the audio thread.
    /// Even a rebuilt stage on the same route cannot inherit stale UI events.
    pub fn prepare(route: Route, limit_cdbfs: i16) -> Option<Self> {
        if route.plan == 0
            || route.prepare_epoch == 0
            || route.exact_pair == 0
            || !(-12_000..=0).contains(&limit_cdbfs)
        {
            return None;
        }
        let mut current = NEXT_PREPARATION.load(Ordering::Relaxed);
        let preparation = loop {
            let next = current.checked_add(1)?;
            match NEXT_PREPARATION.compare_exchange_weak(
                current,
                next,
                Ordering::Relaxed,
                Ordering::Relaxed,
            ) {
                Ok(_) => break next,
                Err(observed) => current = observed,
            }
        };
        Some(Self {
            limit_cdbfs,
            state: StageState::AwaitingPress(Trial {
                preparation,
                route,
                ordinal: 1,
                peak_cdbfs: (-6_000i16).min(limit_cdbfs),
            }),
            last_press: 0,
            successor: None,
            completed_trial: None,
            single_repeat: false,
            completed_repeat: None,
            product_observation: None,
            last_passed: None,
            pressed: 0,
            body_claimed: false,
        })
    }

    // Allocate a distinct preparation off RT. A repeat retains the qualified
    // level but cannot become a new host safety qualification.
    pub(crate) fn prepare_single_repeat(safety: Trial) -> Option<(Self, Trial)> {
        let mut stages = Self::prepare(safety.route, safety.peak_cdbfs)?;
        let StageState::AwaitingPress(prepared) = stages.state else {
            return None;
        };
        let trial = Trial {
            peak_cdbfs: safety.peak_cdbfs,
            ordinal: safety.ordinal,
            ..prepared
        };
        stages.state = StageState::AwaitingPress(trial);
        stages.single_repeat = true;
        Some((stages, trial))
    }

    pub fn state(&self) -> StageState {
        self.state
    }

    pub(crate) fn completed_repeat(&self, trial: Trial) -> bool {
        self.state == StageState::Complete && self.completed_repeat == Some(trial)
    }

    pub fn completed_trial(&self) -> Option<Trial> {
        (self.state == StageState::Complete)
            .then_some(self.completed_trial)
            .flatten()
    }

    /// An explicit, increasing user press, valid for only the expected stage.
    pub fn press(&mut self, press_seq: u64, expected_trial: Trial) -> bool {
        if self.successor.is_some()
            || press_seq == u64::MAX
            || press_seq <= self.last_press
            || self.state != StageState::AwaitingPress(expected_trial)
        {
            return false;
        }
        let Some(bit) = 1u16.checked_shl(u32::from(expected_trial.ordinal)) else {
            return false;
        };
        self.last_press = press_seq;
        self.pressed |= bit;
        self.state = StageState::Checking(expected_trial);
        true
    }

    /// Only the same command owner may retain an explicit start over the
    /// adjacent safety levels its `carry` reaches. This must not make
    /// press(seq, ...) replayable, nor step over the look at the master.
    pub fn bind_adjacent_step(&mut self, previous: Trial, seq: u64, carry: Carry) -> bool {
        let StageState::AwaitingPress(next) = self.state else {
            return false;
        };
        if self.single_repeat
            || self.successor.is_some()
            || self.last_press != seq
            || self.last_passed != Some(previous)
            || !carry.reaches_past(previous.ordinal, self.limit_cdbfs)
            || self.pressed != carry.pressed_by(previous.ordinal, self.limit_cdbfs)
            || seq == 0
            || seq == u64::MAX
            || previous.preparation != next.preparation
            || previous.route != next.route
            || previous.ordinal.checked_add(1) != Some(next.ordinal)
            || previous.peak_cdbfs > next.peak_cdbfs
            || next.peak_cdbfs > self.limit_cdbfs
        {
            return false;
        }
        self.successor = Some((next, seq));
        true
    }

    pub fn begin_prepared_command(&mut self, seq: u64, trial: Trial) -> bool {
        let Some(expected) = self.successor.take() else {
            return self.press(seq, trial);
        };
        if expected != (trial, seq) || self.state != StageState::AwaitingPress(trial) {
            self.state = StageState::Stopped(Trip::StateUnknown);
            return false;
        }
        self.state = StageState::Checking(trial);
        true
    }

    /// Let the press that covered the loud pilots start the body, once.
    /// Its history must be exactly the one its review allows: two presses on a
    /// first-time route, one on a verified repeat. Any other mix is refused.
    /// This is not a PRE permission; POST mute and live gates remain mandatory.
    pub fn take_body_action(
        &mut self,
        final_trial: Trial,
        action: u64,
        review: RouteReview,
    ) -> Option<std::num::NonZeroU64> {
        let carry = match review {
            RouteReview::RequirePress => Carry::TwoPresses,
            RouteReview::VerifiedRepeat => Carry::Whole,
            RouteReview::Stop(_) => return None,
        };
        if self.body_claimed
            || self.product_observation.is_none()
            || self.completed_trial() != Some(final_trial)
            || action == 0
            || self.last_press != action
            || self.pressed != carry.pressed_by(final_trial.ordinal, self.limit_cdbfs)
        {
            return None;
        }
        self.body_claimed = true;
        std::num::NonZeroU64::new(action)
    }

    pub(crate) fn checking_press(&self, trial: Trial) -> Option<u64> {
        (self.state == StageState::Checking(trial)).then_some(self.last_press)
    }

    /// Cancel only the current trial. Late completion for this trial cannot
    /// advance the plan, and a stale writer cannot cancel a different trial.
    pub fn interrupt(&mut self, trial: Trial) -> bool {
        self.stop_trial(trial, Trip::Interrupted)
    }

    /// Preserve the blocked callback reason without letting a late update
    /// relabel a manual stop or an unrelated trial.
    pub(crate) fn withhold_trial(&mut self, trial: Trial, reason: Withhold) -> bool {
        self.stop_trial(trial, Trip::Withheld(reason))
    }

    fn stop_trial(&mut self, trial: Trial, reason: Trip) -> bool {
        if self.state != StageState::Checking(trial) {
            return false;
        }
        self.state = StageState::Stopped(reason);
        true
    }

    /// This moves only the plan. It never arms an audio callback or resumes
    /// after an interruption. The on-block gate still owns any rendering.
    pub(crate) fn conclude_after_write(
        &mut self,
        evidence: VerdictEvidence,
        completed_write: bool,
    ) -> bool {
        self.evaluate(evidence, completed_write, false)
    }

    /// Only the returned product writer can distinguish a structurally
    /// absent observer from a lost observation. No quiet sample is invented.
    pub(crate) fn conclude_product_write(
        &mut self,
        evidence: VerdictEvidence,
        completed_write: bool,
        observation: WitnessObservation,
        action: u64,
    ) -> bool {
        if self.checking_press(evidence.trial) != Some(action)
            || evidence.heard_by_other_instance != observation.measured_leak()
        {
            return false;
        }
        // Losing an observer mid-ladder is never structural absence,
        // and attaching one changes the route just as decisively.
        if self
            .product_observation
            .is_some_and(|prior| prior != observation)
            && observation != WitnessObservation::Heard
        {
            return self.stop_trial(evidence.trial, Trip::StateUnknown);
        }
        let no_quiet_proof = matches!(
            observation,
            WitnessObservation::Unobserved | WitnessObservation::Unsynchronised
        );
        let accepted = self.evaluate(evidence, completed_write, no_quiet_proof);
        if accepted {
            self.product_observation = Some(observation);
        }
        accepted
    }

    fn evaluate(
        &mut self,
        evidence: VerdictEvidence,
        completed_write: bool,
        unobserved: bool,
    ) -> bool {
        let StageState::Checking(expected) = self.state else {
            return false;
        };
        if evidence.trial != expected {
            return false;
        }
        if !completed_write
            && evidence.heard_by_other_instance != Some(true)
            && !evidence
                .peak_gain_db
                .is_some_and(|gain| gain.is_finite() && gain >= 20.0)
        {
            return false;
        }
        let trip = if evidence.heard_by_other_instance == Some(true) {
            Some(Trip::Leak)
        } else if !completed_write {
            Some(Trip::GainTooHigh)
        } else if evidence.reached_exact_post == Some(false) {
            Some(Trip::NoPath)
        } else if evidence.reached_exact_post.is_none()
            || (evidence.heard_by_other_instance.is_none() && !unobserved)
            || evidence.peak_gain_db.is_some_and(|gain| !gain.is_finite())
        {
            Some(Trip::StateUnknown)
        } else if let Some(gain) = evidence.peak_gain_db.filter(|value| value.is_finite()) {
            (gain >= 20.0).then_some(Trip::GainTooHigh)
        } else if expected.ordinal > 1 {
            Some(Trip::StateUnknown)
        } else {
            None // The first low pilot proves path and leak only.
        };
        if let Some(reason) = trip {
            self.state = StageState::Stopped(reason);
        } else if self.single_repeat {
            self.state = StageState::Complete;
            self.completed_repeat = Some(expected);
        } else if expected.ordinal >= 4 && expected.peak_cdbfs == self.limit_cdbfs {
            self.state = StageState::Complete;
            self.completed_trial = Some(expected);
        } else {
            self.last_passed = Some(expected);
            let next_level = match expected.ordinal {
                1 => -4_000,
                2 => -2_000,
                _ => expected.peak_cdbfs.saturating_add(600),
            }
            .min(self.limit_cdbfs);
            self.state = StageState::AwaitingPress(Trial {
                ordinal: expected.ordinal + 1,
                peak_cdbfs: next_level,
                ..expected
            });
        }
        true
    }
    #[cfg(test)]
    fn conclude(&mut self, evidence: VerdictEvidence) -> bool {
        self.conclude_after_write(evidence, true)
    }
}

#[cfg(test)]
mod tests;
