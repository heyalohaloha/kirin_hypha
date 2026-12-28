//! Why a take ended on the Rust side. The numbers are ProductWaitCause.h's
//! `Cause`; a source contract test keeps the two in step.
/// A take nobody pressed reached the end of its 180 seconds: nothing was lost.
pub(crate) const BODY_EXPIRED: u8 = 8;
pub(crate) const START_EXPIRED: u8 = 44;
pub(crate) const PRE_REJECTED: u8 = 45;
pub(crate) const CONTINUATION_EXPIRED: u8 = 46;
pub(crate) const CONTINUATION_LOST: u8 = 47;
pub(crate) const CAPTURE_INVALID: u8 = 48;
pub(crate) const POST_RETURNED_FIRST: u8 = 49;
pub(crate) const SIGNAL_NOT_RETURNED: u8 = 50;
pub(crate) const RETURN_TOO_LOUD: u8 = 51;
pub(crate) const DELAY_CHANGED: u8 = 52;
pub(crate) const MEASUREMENT_REJECTED: u8 = 53;
/// Too many other takes still protect an output; 54 is the processor's own.
pub(crate) const TOO_MANY_MUTED: u8 = 55;

/// Which of the return checks refused the next stage.
pub(crate) fn refused_return(
    moved: bool,
    changed: bool,
    gain: f32,
    reached_exact_post: Option<bool>,
) -> u8 {
    if moved {
        DELAY_CHANGED
    } else if gain.is_finite() && gain >= 20.0 {
        RETURN_TOO_LOUD
    } else if changed || !gain.is_finite() || reached_exact_post != Some(true) {
        SIGNAL_NOT_RETURNED
    } else {
        MEASUREMENT_REJECTED
    }
}

pub(crate) fn note_missing_return(owner: &mut super::KirinSignalTrialOwner, finished: bool) {
    if !finished {
        owner.control.note_end(SIGNAL_NOT_RETURNED);
    }
}
