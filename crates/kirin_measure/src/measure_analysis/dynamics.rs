//! Non-RT timing from a caller-proven PRE/POST gain envelope, not sample peaks.
use crate::measure_low_band::{gain_transition_bounds, LowBandGainTransition};
use crate::measure_presentation::repeats::subtraction_roundoff;
use crate::measure_probe_response::{static_gain, StaticGain};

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

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum StaticStepReadback {
    Settled(StaticGain),
    Unsettled {
        min_output_dbfs: f64,
        max_output_dbfs: f64,
    },
}

/// Compare the trailing complete carrier windows of one aligned step.
/// The qualified caller chooses a whole-cycle aperture and excludes the
/// synchronization prefix and the next step. No padding or extrapolation.
pub fn read_static_step(
    pre: &[f32],
    post: &[f32],
    frames_per_observation: u32,
    sample_rate_hz: u32,
    verified_floor_dbfs: f64,
) -> Option<StaticStepReadback> {
    const SETTLING_TOLERANCE_DB: f64 = 0.05;
    if !(8_000..=384_000).contains(&sample_rate_hz)
        || frames_per_observation == 0
        || !(-300.0..0.0).contains(&verified_floor_dbfs)
        || pre.len() != post.len()
    {
        return None;
    }
    let aperture = frames_per_observation as usize;
    let horizon = sample_rate_hz.div_ceil(10) as usize;
    let count = horizon.div_ceil(aperture).max(2);
    let start = pre.len().checked_sub(count.checked_mul(aperture)?)?;
    let tail = pre[start..]
        .chunks_exact(aperture)
        .zip(post[start..].chunks_exact(aperture));
    let (mut in_lo, mut in_hi) = (f64::INFINITY, f64::NEG_INFINITY);
    let (mut lo, mut hi) = (f64::INFINITY, f64::NEG_INFINITY);
    for (pre, post) in tail {
        let gain = static_gain(pre, post).ok()?;
        if gain.input_rms_dbfs < verified_floor_dbfs || gain.output_rms_dbfs < verified_floor_dbfs {
            return None;
        }
        in_lo = in_lo.min(gain.input_rms_dbfs);
        in_hi = in_hi.max(gain.input_rms_dbfs);
        lo = lo.min(gain.output_rms_dbfs);
        hi = hi.max(gain.output_rms_dbfs);
    }
    // Opposite excursions around the last window can each fall within
    // tolerance yet disagree with one another. Bound the observed spread.
    let unsettled = |lower, upper| {
        upper - lower
            > SETTLING_TOLERANCE_DB + subtraction_roundoff(lower, upper, SETTLING_TOLERANCE_DB)
    };
    if unsettled(in_lo, in_hi) {
        return None;
    }
    if unsettled(lo, hi) {
        return Some(StaticStepReadback::Unsettled {
            min_output_dbfs: lo,
            max_output_dbfs: hi,
        });
    }
    static_gain(&pre[start..], &post[start..])
        .ok()
        .map(StaticStepReadback::Settled)
}
