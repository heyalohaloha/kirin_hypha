//! All analysis is on the worker. No frame can be obtained from labels,
//! generated output alone, zero filling, an old run, or a repeated receipt.
use super::{AnalysisRecipe, Treatment::*, VerifiedTake};
use kirin_measure::{
    channel_layout::LayoutId,
    measure_dynamics_timing::{self as dynamics, StaticStepReadback},
    measure_group_delay as group, measure_harmonics as harmonics,
    measure_offline::{
        decay, dynamics as transition, harmonics as tone, history, level_frequency as grid,
        time_response as time,
    },
    measure_probe_delay::consistent_pilot_takes,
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

#[path = "measure_metric_analysis.rs"]
mod analysis;
#[path = "measure_axis_repeats.rs"]
mod axis;
#[path = "measure_external_reference.rs"]
mod external;
#[path = "measure_tone_group.rs"]
mod tone_group;
pub(super) use analysis::{analyse, metric_gain};
// Boxing would add a heap allocation per reading; readings are moved once, not copied.
#[allow(clippy::large_enum_variant)]
pub enum Reading {
    Excess(Option<external::Excess>),
    Quiet(Option<([f64; 3], harmonics::HarmonicFloor)>),
    ToneGroup(Option<Vec<tone::Harmonics>>),
    Column(Option<Vec<[f64; 11]>>),
    AttackRelease(Option<timing_repeats::ObservedTiming>),
    TimeStep(Option<steps::StepRepeats>),
    Sync {
        lag_samples: f64,
    },
    Pink(response::pink::PinkResponse),
    Levels {
        trials: [[f64; 4]; 3],
        true_peak: bool,
    },
    UnqualifiedSweep,
    Sweep {
        observations: [QualifiedSweepObservation; 3],
        gain: Vec<response::RepeatedGain>,
        trace: Option<response::log_sweep::MeasuredTrace>,
        lag: f64,
    },
    Orders(Vec<[tone::Repeatability; 4]>),
    Impulse(time::ImpulseResponse),
    GroupDelay(Vec<group::GroupDelayBin>),
    Step(time::StepResponse),
    Static(StaticStepReadback),
    Dynamics(dynamics::GainStepTiming, transition::GainTransition),
    Grid(grid::GridPoint),
    StaticGap(f64, Option<[f64; 2]>),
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
fn measure_level_repeats(t: &VerifiedTake, rate: u32, peak: bool) -> Option<[f64; 4]> {
    // Return no missing-as-zero slot: all four values are observed. For
    // loudness use the integrated gate over the entire four-second body.
    let layout = if t.sealed.channels() == 1 {
        LayoutId::Mono
    } else {
        LayoutId::Stereo
    };
    let sent = if t.sealed.channels() == 1 {
        t.source().to_vec()
    } else {
        t.pre
            .iter()
            .zip(&t.right)
            .flat_map(|(&l, &r)| [l, r])
            .collect()
    };
    let returned = &t.stereo_post;
    let pre = capture_level(rate, layout, &sent).ok()?;
    let post = capture_level(rate, layout, returned).ok()?;
    let pair = if peak {
        [
            pre.capture_true_peak_dbtp?,
            post.capture_true_peak_dbtp?,
            pre.sample_peak_dbfs?,
            post.sample_peak_dbfs?,
        ]
    } else {
        use kirin_measure::measure_probe_level::capture_integrated_level;
        if t.source().len() != rate as usize * 4 || layout != LayoutId::Stereo {
            return None;
        }
        let integrated = capture_integrated_level(rate, layout, &sent)?;
        if (integrated + 20.).abs() >= 0.01 {
            return None;
        }
        [
            integrated,
            capture_integrated_level(rate, layout, returned)?,
            pre.capture_true_peak_dbtp?,
            post.capture_true_peak_dbtp?,
        ]
    };
    pair.iter().all(|n| n.is_finite()).then_some(pair)
}

fn levels(t: &VerifiedTake, rate: u32) -> Option<(ProbeLevel, ProbeLevel)> {
    let layout = if t.sealed.channels() == 1 {
        LayoutId::Mono
    } else {
        LayoutId::Stereo
    };
    let sent = if t.sealed.channels() == 1 {
        t.source().to_vec()
    } else {
        t.pre
            .iter()
            .zip(&t.right)
            .flat_map(|(&l, &r)| [l, r])
            .collect()
    };
    Some((
        capture_level(rate, layout, &sent).ok()?,
        capture_level(rate, layout, &t.stereo_post).ok()?,
    ))
}

// A LEVEL × FREQ grid reports the fundamental gain of each real acquisition.
// Broadband RMS would incorrectly include the contribution of distortion.
// A 1 kHz static step is not a grid reading through the initial attack.
// Use only the last 100 ms (ten 10 ms, whole-cycle windows), after checking
// a disjoint post-tail interval from this capture. An unavailable source is
// not zeroed, and no noise-floor estimate is borrowed from another take.
fn quiet_reference(t: &VerifiedTake, rate: u32) -> Option<usize> {
    let tail = t.sealed.host_span()?;
    let channels = t.sealed.channels();
    let quiet = (rate / 10) as usize;
    let safety = t
        .end
        .checked_add(t.pilot.lag_samples().ceil() as i64)?
        .checked_add(i64::from(rate))?
        .checked_add(quiet as i64)?;
    if tail.end < safety
        || t.plan.interval.end != usize::try_from(t.end.checked_sub(t.first.position)?).ok()?
    {
        return None;
    }
    let pcm = t.sealed.samples()?;
    let start = pcm.len().checked_sub(quiet.checked_mul(channels)?)?;
    if pcm
        .get(start..)?
        .iter()
        .any(|v| !v.is_finite() || v.abs() >= 1e-5)
    {
        return None;
    }
    Some(quiet)
}

fn static_window(t: &VerifiedTake) -> Option<(StaticStepReadback, usize)> {
    let rate = t.sealed.sample_rate_hz();
    if !rate.is_multiple_of(100)
        || t.source().len() != rate as usize
        || t.post.len() != rate as usize
    {
        return None;
    }
    let quiet = quiet_reference(t, rate)?;
    // -100 dBFS is an observed upper bound here, not a made-up noise trace.
    let state = dynamics::read_static_step(t.source(), &t.post, rate / 100, rate, -100.)?;
    Some((state, t.source().len().checked_sub(quiet)?))
}

fn static_readback(takes: &[VerifiedTake], key: grid::GridKey, fs: f64) -> Option<Reading> {
    if key.bin != 1000 || takes.len() != 3 {
        return None;
    }
    let pre = takes[0].source();
    let input = 10.
        * (2. * pre.iter().map(|v| f64::from(*v).powi(2)).sum::<f64>() / pre.len() as f64).log10();
    if !input.is_finite() || (input - f64::from(key.input_mdbfs) / 1000.).abs() > 0.1 {
        return None;
    }
    let (mut min, mut max) = (f64::INFINITY, f64::NEG_INFINITY);
    let mut settled = true;
    let mut start = None;
    for t in takes {
        let Some((result, offset)) = static_window(t) else {
            return Some(Reading::StaticGap(input, None));
        };
        if start.is_some_and(|before| before != offset) {
            return None;
        }
        start = Some(offset);
        match result {
            StaticStepReadback::Settled(g) => {
                min = min.min(g.output_rms_dbfs);
                max = max.max(g.output_rms_dbfs);
            }
            StaticStepReadback::Unsettled {
                min_output_dbfs,
                max_output_dbfs,
            } => {
                settled = false;
                min = min.min(min_output_dbfs);
                max = max.max(max_output_dbfs);
            }
        }
    }
    if !settled {
        return Some(Reading::StaticGap(input, Some([min, max])));
    }
    let start = start?;
    let x = double(takes[0].source().get(start..)?);
    let y = takes
        .iter()
        .map(|t| double(&t.post[start..]))
        .collect::<Vec<_>>();
    let inputs = [0usize, 1, 2].map(|i| grid::GridTake {
        capture_id: takes[i].id().get().into(),
        recipe_id: takes[i].safety.trial().route.plan.into(),
        pre: &x,
        post: &y[i],
        quiet_post: None,
    });
    let point = grid::level_frequency_point(grid::GridKey { bin: 100, ..key }, fs, inputs).ok()?;
    Some(Reading::Grid(point))
}
