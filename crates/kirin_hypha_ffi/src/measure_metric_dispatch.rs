//! All analysis is on the worker. No frame can be obtained from labels,
//! generated output alone, zero filling, an old run, or a repeated receipt.
use super::{AnalysisRecipe, Treatment::*, VerifiedTake};
use kirin_measure::{
    channel_layout::LayoutId,
    measure_auto_inventory::session::Cell,
    measure_dynamics_timing::{self as dynamics, StaticStepReadback},
    measure_group_delay as group, measure_harmonics as harmonics,
    measure_offline::{
        decay, dynamics as transition, harmonics as tone, history, level_frequency as grid,
        time_response as time,
    },
    measure_probe_delay::{delay_reading, same_path_takes, DelayReading},
    measure_probe_hardware::{
        calibration_set::HardwareCalibrationSet, HardwareContext, HardwareLevel,
    },
    measure_probe_level::{capture_level, ProbeLevel},
    measure_probe_response::{self as response, QualifiedSweepObservation, SweepNoiseFloor},
    measure_processing_load as load,
    measure_purpose_plan::{alias, imd, stereo},
};
use std::num::NonZeroU64;

#[derive(Clone, Copy)]
pub enum MetricPlan<'a> {
    Sync,
    Pink,
    TimeStep,
    TimeBurst,
    SilentReturn,
    ToneGroup(bool),
    Column(stereo::StereoStimulusAxis),
    AttackRelease,
    Sweep,
    LogOrders,
    Impulse {
        hold: usize,
    },
    GroupDelay {
        band: [f64; 2],
    },
    Step {
        edge: usize,
        plateau: usize,
        hold: usize,
    },
    Static {
        aperture: u32,
    },
    Dynamics {
        aperture: u32,
        step: usize,
    },
    Grid(grid::GridKey),
    StaticTone(grid::GridKey),
    Harmonics {
        bin: u32,
        orders: u16,
    },
    PairProjection(imd::ImdDesignRecipe, f64),
    FoldProjection {
        peak: f64,
        ceiling: f64,
    },
    Imd {
        kind: imd::ImdDesignRecipe,
        peak: f64,
    },
    Fold {
        bin: u32,
        order: u32,
        peak: f64,
        ceiling: f64,
    },
    Matrix {
        basis: stereo::StereoStimulusBasis,
        peak: f64,
        ceiling: f64,
        determinant: f64,
    },
    Level,
    Peak,
    History {
        bin: usize,
    },
    Hardware {
        baseline: &'a HardwareCalibrationSet<'a>,
        context: HardwareContext,
        id: NonZeroU64,
    },
    Decay {
        arrival: usize,
    },
    Cpu,
    /// One of the three low-frequency takes; its rows need the raw windows.
    LowTake(kirin_measure::measure_auto_inventory::session::Family),
}

pub struct TimingWindow<'a> {
    pub id: NonZeroU64,
    pub expected: &'a [load::HostBlockIdentity],
    pub observed: &'a [(load::TimingEvidence, load::TimingEvidence)],
}

#[derive(Default)]
pub struct ControlEvidence<'a> {
    pub floor: Option<SweepNoiseFloor>,
    pub harmonic_floor: Option<harmonics::HarmonicFloor>,
    pub envelope_floor_dbfs: Option<f64>,
    pub detection_floor: Option<f64>,
    pub relative_decay_floor: Option<f64>,
    pub timing: Option<TimingWindow<'a>>,
    // Receipts of separately established bypass/oversampling treatments.
    pub direct: Option<NonZeroU64>,
    pub oversampled: Option<NonZeroU64>,
}

#[path = "measure_step_repeats.rs"]
mod steps;

#[path = "measure_dynamic_repeats.rs"]
mod timing_repeats;
pub use timing_repeats::ObservedTiming;

#[path = "measure_metric_analysis.rs"]
mod analysis;
pub(crate) use analysis::compressor;
#[path = "measure_axis_repeats.rs"]
mod axis;
#[path = "measure_external_reference.rs"]
mod external;
#[path = "measure_tone_group.rs"]
mod tone_group;
pub(super) use analysis::{analyse, metric_gain};
#[path = "measure_auto_low_profile.rs"]
mod low_profile;
pub(super) use low_profile::analyse as auto_low_profile;
// Boxing would add a heap allocation per reading; readings are moved once, not copied.
#[allow(clippy::large_enum_variant)]
pub enum Reading {
    Excess(Option<external::Excess>),
    Quiet(Option<([f64; 3], harmonics::HarmonicFloor, bool)>),
    ToneGroup(Option<Vec<tone::Harmonics>>),
    Column(Option<Vec<[f64; 11]>>),
    AttackRelease(Option<timing_repeats::ObservedTiming>),
    TimeStep(Option<steps::StepRepeats>),
    TimeStepNearZero,
    /// The gain change in dB of three takes whose gain does not follow the level.
    GainUnchanged([f64; 3]),
    Sync(DelayReading),
    Pink(response::pink::PinkResponse),
    Levels {
        trials: [[f64; 4]; 3],
        true_peak: bool,
        post_clip_warning: bool,
    },
    UnqualifiedSweep,
    ClockUnstableSweep,
    Sweep {
        observations: [QualifiedSweepObservation; 3],
        gain: Vec<response::RepeatedGain>,
        trace: Option<response::log_sweep::MeasuredTrace>,
        waterfall: Option<response::log_sweep::Waterfall>,
        lag: f64,
    },
    Orders(response::log_sweep::RepeatedOrders),
    Impulse(time::ImpulseResponse),
    GroupDelay(Vec<group::GroupDelayBin>),
    Step(time::StepResponse),
    Static(StaticStepReadback),
    Dynamics(dynamics::GainStepTiming, transition::GainTransition),
    Grid(grid::GridPoint),
    StaticReady(grid::GridPoint, f64, bool),
    StaticGap(f64, Option<[f64; 2]>, StaticTail),
    Harmonics(harmonics::HarmonicReadback, tone::Harmonics),
    Imd(imd::ImdReadback),
    Fold(Vec<alias::AliasProductReadback>),
    Matrix(Vec<stereo::StereoTransferBin>),
    Level {
        sent: ProbeLevel,
        returned: ProbeLevel,
    },
    History(history::HistoryVerdict),
    Hardware(HardwareLevel),
    Decay(decay::Decay),
    Cpu(load::ProcessingLoadSummary),
    LowTake(kirin_measure::measure_auto_inventory::session::Family),
}

fn double(x: &[f32]) -> Vec<f64> {
    x.iter().copied().map(f64::from).collect()
}

fn envelope(signal: &[f32], n: usize) -> Option<Vec<f64>> {
    if n == 0 || !signal.len().is_multiple_of(n) {
        return None;
    }
    Some(
        signal
            .chunks_exact(n)
            .map(|bin| (bin.iter().map(|&v| f64::from(v).powi(2)).sum::<f64>() / n as f64).sqrt())
            .collect(),
    )
}

fn stable_gain(
    t: &VerifiedTake,
    range: std::ops::Range<usize>,
    aperture: u32,
    floor: f64,
) -> Option<f64> {
    match dynamics::read_static_step(
        t.source().get(range.clone())?,
        t.post.get(range)?,
        aperture,
        t.sealed.sample_rate_hz(),
        floor,
    )? {
        StaticStepReadback::Settled(gain) => Some(10f64.powf(gain.gain_db / 20.)),
        StaticStepReadback::Unsettled { .. } => None,
    }
}

fn timing(t: &VerifiedTake, window: &TimingWindow<'_>) -> Option<load::ProcessingLoadSummary> {
    if t.id() != window.id
        || window.observed.is_empty()
        || window.observed[0].0.block.sample_position != t.first.position
    {
        return None;
    }
    let mut samples = Vec::with_capacity(window.observed.len());
    let mut last = None;
    for &(a, b) in window.observed {
        let k = a.block;
        if k.sample_rate_hz != t.sealed.sample_rate_hz()
            || k.pair_epoch != t.safety.trial().route.exact_pair
            || k.sample_position < t.first.position
            || last.is_some_and(|pos| pos != k.sample_position)
        {
            return None;
        }
        let end = k.sample_position.checked_add(i64::from(k.frames))?;
        if end > t.end {
            return None;
        }
        last = Some(end);
        samples.push(load::measure_interval(a, b)?);
    }
    if last != Some(t.end) {
        return None;
    }
    load::summarize_expected(&samples, window.expected)
}

fn history_observation(t: &VerifiedTake, key: u128, bin: usize) -> Option<history::Observation> {
    Some(history::Observation {
        comparison_key: key,
        capture_id: t.id().get().into(),
        gain_db: metric_gain(t, MetricPlan::History { bin })?,
        phase_deg: None,
    })
}

fn average(slice: &[f32]) -> Option<f64> {
    if slice.is_empty() {
        return None;
    }
    let mean = slice.iter().map(|&v| f64::from(v)).sum::<f64>() / slice.len() as f64;
    // Require a genuinely settled plateau, not a peak or the end of a ramp.
    slice
        .iter()
        .all(|&v| (f64::from(v) - mean).abs() <= 1e-6 + mean.abs() * 0.005)
        .then_some(mean)
}

fn group_matrix(
    a: &VerifiedTake,
    b: &VerifiedTake,
    plan: stereo::StereoSweepPlan,
    floor: f64,
    determinant: f64,
) -> Option<Reading> {
    if a.sealed.channels() != 2
        || b.sealed.channels() != 2
        || (a.pilot.lag_samples() - b.pilot.lag_samples()).abs() > 0.1
    {
        return None;
    }
    use stereo::StereoStimulusAxis as Axis;
    let axes = plan.passes();
    let mut raw = Vec::new();
    for (t, axis) in [(a, axes[0]), (b, axes[1])] {
        let expected = match axis {
            Axis::Left => Left,
            Axis::Right => Right,
            Axis::Mid => Mid,
            Axis::Side => Side,
        };
        if t.plan.treatment != expected {
            return None;
        }
        let source = plan.render_pass_offline(axis).ok()?;
        if source.len() != t.pre.len()
            || source
                .iter()
                .zip(t.pre.iter().zip(&t.right))
                .any(|(v, (&l, &r))| v[0].to_bits() != l.to_bits() || v[1].to_bits() != r.to_bits())
        {
            return None;
        }
        let observed = t.stereo_post.as_chunks::<2>().0.to_vec();
        raw.push((source, observed, t.id()));
    }
    let passes = [0usize, 1].map(|i| stereo::StereoCapturedPass {
        axis: axes[i],
        receipt_id: raw[i].2,
        pre: &raw[i].0,
        post: &raw[i].1,
    });
    plan.analyze_captured(passes, floor, determinant)
        .map(Reading::Matrix)
}

fn imd_channel(t: &VerifiedTake) -> imd::ImdCapturedChannel<'_> {
    imd::ImdCapturedChannel {
        receipt_id: t.id(),
        samples: &t.post,
    }
}
fn fold_channel(t: &VerifiedTake) -> alias::AliasCapture<'_> {
    alias::AliasCapture {
        receipt_id: t.id(),
        samples: &t.post,
    }
}
include!("measure_metric_levels.rs");

include!("measure_metric_static.rs");

#[cfg(test)]
mod static_three_classes_tests {
    use super::*;
    use kirin_measure::measure_probe_signal::program::resolve_cell;

    #[test]
    fn thresholds_are_strict_and_modeled_long_tail_is_reference() {
        assert_eq!(two_window_class(0.0), Some(StaticClass::Settled));
        assert_eq!(two_window_class(0.009_9), Some(StaticClass::Settled));
        assert_eq!(
            two_window_class(f64::from_bits(0.01_f64.to_bits() - 1)),
            Some(StaticClass::Settled)
        );
        assert_eq!(two_window_class(0.01), Some(StaticClass::Near));
        assert_eq!(two_window_class(0.049_9), Some(StaticClass::Near));
        assert_eq!(
            two_window_class(f64::from_bits(0.05_f64.to_bits() - 1)),
            Some(StaticClass::Near)
        );
        assert_eq!(two_window_class(0.05), Some(StaticClass::Moving));
        assert_eq!(two_window_class(f64::NAN), None);
        let window = |end: f64, tau: f64, amplitude: f64| {
            -amplitude * tau * (((0.1 - end) / tau).exp() - (-end / tau).exp()) / 0.1
        };
        let delta = |end: f64, tau: f64, amplitude: f64| {
            (window(end, tau, amplitude) - window(end - 0.1, tau, amplitude)).abs()
        };
        for (tau, expected) in [
            (0.05, StaticClass::Settled),
            (0.32, StaticClass::Settled),
            (1.30, StaticClass::Near),
        ] {
            assert_eq!(two_window_class(delta(2., tau, 0.9375)), Some(expected));
        }
        assert_eq!(
            two_window_class(delta(2., 1.3, 3.)),
            Some(StaticClass::Moving)
        );
        assert_eq!(
            two_window_class(delta(1., 0.32, 0.9375)),
            Some(StaticClass::Near)
        );
        // The approximate nominal one-point error at t=.962 is not a
        // 100-ms readout value; the latter is checked independently.
        assert!((window(1., 0.32, 0.9375) + 0.048_353_203).abs() < 1e-9);
    }

    #[test]
    fn every_level_is_read_at_the_length_its_program_plays() {
        for rate in [44_100, 48_000, 96_000, 192_000] {
            for level in (-6000..=0).step_by(50) {
                let cell = Cell::Static(level);
                let plan = resolve_cell(cell, rate, NonZeroU64::MIN, 1, 0.).unwrap();
                let key = grid::GridKey {
                    bin: 1000,
                    input_mdbfs: i32::from(level) * 10,
                };
                assert_eq!(
                    auto_static_frames(key, f64::from(rate)),
                    Some(plan.recipe.frames.get() as f64),
                    "{level} at {rate}"
                );
            }
        }
    }

    #[test]
    fn both_dwell_lengths_keep_the_last_window_and_require_carrier() {
        for (rate, seconds) in [(44_100, 1), (44_100, 2), (48_000, 1), (48_000, 2)] {
            let n = seconds * rate;
            let w = rate / 10;
            let pre: Vec<f32> = (0..n)
                .map(|i| {
                    (0.2 * (std::f64::consts::TAU * 1000. * i as f64 / rate as f64).sin()) as f32
                })
                .collect();
            let mut post: Vec<f32> = pre.iter().map(|v| 0.5 * v).collect();
            for (delta, expected) in [
                (0.009, StaticClass::Settled),
                (0.03, StaticClass::Near),
                (0.07, StaticClass::Moving),
            ] {
                let factor = (0.5 * 10_f64.powf(-delta / 20.)) as f32;
                for (j, v) in post[n - 2 * w..n - w].iter_mut().enumerate() {
                    *v = pre[n - 2 * w + j] * factor;
                }
                let (last, observed) = static_gain_tail(&pre, &post, w, rate as f64).unwrap();
                assert!((last - 20. * 0.5_f64.log10()).abs() < 1e-6);
                assert!((observed - delta).abs() < 1e-6);
                assert_eq!(two_window_class(observed), Some(expected));
            }
            post[n - w..].fill(0.);
            assert_eq!(static_gain_tail(&pre, &post, w, rate as f64), None);
        }
    }
}
