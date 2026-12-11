//! Non-RT timing from a caller-proven PRE/POST gain envelope, not sample peaks.
use crate::measure_low_band::{gain_transition_bounds, LowBandGainTransition};

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct TriggerTimingBound {
    pub lower_ms: f64,
    pub upper_ms: f64,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct GainStepTiming {
    /// Time from the independently aligned stimulus step to 63% of the gain change.
    pub from_step_to_63_percent: Option<TriggerTimingBound>,
    pub transition_10_to_90_percent: LowBandGainTransition,
}

/// Index zero must refer to the verified stimulus step boundary. The caller
/// owns the two independently established gain plateaus and a qualified
/// carrier envelope that spans enough cycles. The same method works for an
/// increasing or decreasing gain. Timing is bounded by observation resolution.
pub fn measure_gain_step_timing(
    envelope: &[f32],
    initial_gain: f32,
    final_gain: f32,
    frames_per_observation: u32,
    sample_rate_hz: u32,
) -> Option<GainStepTiming> {
    let transition = gain_transition_bounds(
        envelope,
        initial_gain,
        final_gain,
        frames_per_observation,
        sample_rate_hz,
    )?;
    let start = f64::from(initial_gain);
    let change = f64::from(final_gain) - start;
    let progress = |gain: f32| (f64::from(gain) - start) / change;
    let mut crossing = None;
    let mut recrossed = false;
    for (index, &gain) in envelope.iter().enumerate() {
        if progress(gain) >= 0.63 {
            crossing.get_or_insert(index);
        } else if crossing.is_some() {
            recrossed = true;
            break;
        }
    }
    let ms_per_observation =
        1_000.0 * f64::from(frames_per_observation) / f64::from(sample_rate_hz);
    Some(GainStepTiming {
        from_step_to_63_percent: crossing.filter(|&i| i > 0 && !recrossed).map(|i| {
            TriggerTimingBound {
                lower_ms: (i - 1) as f64 * ms_per_observation,
                upper_ms: i as f64 * ms_per_observation,
            }
        }),
        transition_10_to_90_percent: transition,
    })
}
