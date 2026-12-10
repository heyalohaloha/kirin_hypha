//! Typed identity for a SIGNAL curve. No publication or persisted v1 change.
use std::num::NonZeroU32;

use crate::measure_export::{valid_capture_plan, Plan, Source};

/// Only surfaces whose distinct names are already agreed. The key does not
/// grant display eligibility or supply an ordinate for an otherwise missing row.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum SignalCurveSurface {
    Response,
    Phase,
    GroupDelay,
}

/// Independent of the editor's selection ticket or the number of repeated
/// captures inside one run. That repeat count is a plan setting, not an ordinal.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub struct SignalCurveKey<'a> {
    plan_id: &'a str,
    surface: SignalCurveSurface,
    run_ordinal: NonZeroU32,
}

impl<'a> SignalCurveKey<'a> {
    /// The producer supplies a proven run ordinal; callers may not substitute
    /// the plan's repeat count, a UI position, or a newly guessed ordinal.
    pub fn from_signal_plan(
        plan: &'a Plan,
        sample_rate_hz: u32,
        buffer_frames: u32,
        surface: SignalCurveSurface,
        observed_run_ordinal: NonZeroU32,
    ) -> Option<Self> {
        if plan.id.trim().is_empty()
            || !valid_capture_plan(Source::Signal, plan, sample_rate_hz, buffer_frames)
        {
            return None;
        }
        Some(Self {
            plan_id: plan.id.as_str(),
            surface,
            run_ordinal: observed_run_ordinal,
        })
    }

    pub fn parts(self) -> (&'a str, SignalCurveSurface, NonZeroU32) {
        (self.plan_id, self.surface, self.run_ordinal)
    }
}
