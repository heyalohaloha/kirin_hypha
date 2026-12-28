//! Metric dispatch on the worker: one gain per planned metric and one reading
//! per recipe, computed from verified takes only.
use super::*;
#[path = "measure_auto_compressor_fit.rs"]
pub(crate) mod compressor;

pub(in super::super) fn metric_gain(t: &VerifiedTake, metric: MetricPlan<'_>) -> Option<f64> {
    let rate = t.sealed.sample_rate_hz();
    if let Some((bin, skip)) = match metric {
        MetricPlan::Grid(k) => Some((k.bin, 0usize)),
        MetricPlan::StaticTone(k) if k.bin == 1000 => {
            let (settled, offset) = static_window(t)?;
            if !matches!(settled, StaticStepReadback::Settled(_)) {
                return None;
            }
            Some((100, offset))
        }
        MetricPlan::History { bin } => Some((bin, 2usize.checked_mul(rate as usize)?)),
        _ => None,
    } {
        let q = tone::analyze_coherent_tone(
            &double(t.source().get(skip..)?),
            &double(t.post.get(skip..)?),
            None,
            f64::from(rate),
            bin,
        )
        .ok()?;
        let gain = q.post_fundamental_dbfs - q.pre_fundamental_dbfs;
        return gain.is_finite().then_some(gain);
    }
    response::static_gain(t.source(), &t.post)
        .ok()
        .map(|x| x.gain_db)
        .filter(|x| x.is_finite())
}

pub(in super::super) fn analyse(
    recipe: &AnalysisRecipe<'_>,
    takes: &[VerifiedTake],
    c: &ControlEvidence<'_>,
    retain_auto_curves: bool,
) -> Option<Reading> {
    let t = takes.first()?;
    let rate = recipe.sample_rate_hz;
    let fs = f64::from(rate);
    let pre = t.source();
    let post = &t.post;
    let n = pre.len();
    let treatments = takes.iter().map(|x| x.plan.treatment).collect::<Vec<_>>();
    let same = || takes.iter().all(|x| x.source() == pre);
    let repeated = || {
        let [a, b, c] = takes else {
            return None;
        };
        if treatments != [Main; 3] || !same() {
            return None;
        }
        // Tape flutter and noise move the arrival a little between takes. Every
        // take is cut and read at its own arrival, so only a changed path counts.
        same_path_takes([a.pilot, b.pilot, c.pilot]).ok()
    };
    use self::MetricPlan::*;
    match recipe.metric {
        Sync if n == 4096 && takes.iter().all(|x| x.plan.interval == (0..4096)) => {
            repeated()?;
            let [a, b, c] = takes else {
                return None;
            };
            delay_reading([a.pilot, b.pilot, c.pilot])
                .ok()
                .map(Reading::Sync)
        }
        Sync => None,
        AttackRelease => {
            repeated()?;
            Some(match timing_repeats::unchanged(takes, rate) {
                Some(change) => Reading::GainUnchanged(change),
                None => Reading::AttackRelease(timing_repeats::observe(takes, rate)),
            })
        }
        Column(axis) => {
            repeated()?;
            Some(Reading::Column(
                c.floor.and_then(|q| axis::capture(takes, axis, rate, q)),
            ))
        }
        SilentReturn => {
            repeated()?;
            Some(Reading::Quiet(tone_group::floor(takes, rate)))
        }
        ToneGroup(noise) => {
            repeated()?;
            Some(Reading::ToneGroup(tone_group::observe(
                takes,
                rate,
                noise,
                c.harmonic_floor,
            )))
        }
        TimeBurst => {
            repeated()?;
            Some(Reading::TimeStep(steps::burst(takes, rate)))
        }
        TimeStep => {
            repeated()?;
            Some(match steps::observe(takes, rate) {
                Some(steps::StepOutcome::FinalNearZero) => Reading::TimeStepNearZero,
                Some(steps::StepOutcome::Read(read)) => Reading::TimeStep(Some(read)),
                None => Reading::TimeStep(None),
            })
        }
        Pink => {
            repeated()?;
            let input = [0, 1, 2].map(|i| {
                let t = &takes[i];
                response::pink::PinkInput {
                    ticket: t.safety.ticket(),
                    capture: t.id(),
                    pre: t.source(),
                    post: &t.post,
                    lag_samples: t.pilot.lag_samples(),
                }
            });
            response::pink::pink_response(input, rate)
                .ok()
                .map(Reading::Pink)
        }
        Level | Peak if takes.len() == 3 => {
            repeated()?;
            let [x, y, z] = takes else {
                return None;
            };
            let peak = matches!(recipe.metric, Peak);
            let read = |t| measure_level_repeats(t, rate, peak);
            Some(Reading::Levels {
                trials: [read(x)?, read(y)?, read(z)?],
                true_peak: peak,
                post_clip_warning: peak && takes.iter().any(|take|
                    kirin_measure::measure_probe_hardware::response::post_input_clip_warning_interleaved(
                        &take.stereo_post, take.sealed.channels())),
            })
        }
        Peak => None,
        Sweep | LogOrders => {
            let lag = repeated()?;
            use kirin_measure::measure_probe_delay::clock_trend::{classify, Trend};
            let mut coordinates = Vec::with_capacity(3);
            for x in takes {
                coordinates.push((
                    x.first
                        .position
                        .checked_add(i64::try_from(x.plan.interval.start).ok()?)?,
                    x.pilot.lag_samples(),
                ));
            }
            // Only the proven unchanged-clock path has phase/magnitude
            // evidence. The pilot marks alone do not prove in-body correction.
            if classify(&coordinates) != Trend::Stable {
                return Some(Reading::ClockUnstableSweep);
            }

            // Missing or zero background is a missing measurement, never a
            // default floor or a reason to cancel unrelated AUTO recipes.
            if !c.floor.is_some_and(|x| x.is_usable()) {
                return Some(Reading::UnqualifiedSweep);
            }
            let observe = |x: &VerifiedTake| {
                QualifiedSweepObservation::from_aligned_capture(
                    recipe.safety.ticket(),
                    x.id(),
                    x.source(),
                    &x.post,
                    rate,
                    x.pilot.lag_samples(),
                    c.floor?,
                )
                .ok()
                .map(|take| take.on_path(lag))
            };
            let mut runs = [observe(t)?, observe(&takes[1])?, observe(&takes[2])?];
            use response::log_sweep::{
                inverse_floor, repeated_orders_with_floor, Outside, Separated,
            };
            let separate = || -> Option<[Separated; 3]> {
                let floor = inverse_floor(pre, rate, c.floor?)?;
                let reference = c.floor?;
                let take = |i: usize| {
                    let quiet = takes[i].quiet_tail(rate).unwrap_or_default();
                    let after = takes[i].after_body(rate).unwrap_or_default();
                    let outside = Outside {
                        after: &after,
                        quiet: &quiet,
                    };
                    Separated::from_measured(&runs[i], rate, floor)?
                        .with_reference(pre, reference, outside)
                };
                Some([take(0)?, take(1)?, take(2)?])
            };
            if matches!(recipe.metric, LogOrders) {
                return Some(
                    separate()
                        .and_then(|r| repeated_orders_with_floor(&r))
                        .map_or(Reading::UnqualifiedSweep, Reading::Orders),
                );
            }
            // The displayed impulse belongs to the identified latest take,
            // never an invented average of mismatched sample positions.
            let Some(parts) = separate() else {
                return Some(Reading::UnqualifiedSweep);
            };
            let trace = parts[2].aligned_trace();
            for (part, take) in parts.iter().zip(runs.iter_mut()) {
                if part.linear_response(take).is_none() {
                    return Some(Reading::UnqualifiedSweep);
                }
            }
            let gain = response::summarize_qualified_sweep_repeats(
                recipe.safety.ticket(),
                [&runs[0], &runs[1], &runs[2]],
            )
            .ok()?;
            Some(Reading::Sweep {
                observations: runs,
                gain,
                trace,
                waterfall: retain_auto_curves.then(|| parts[2].waterfall()).flatten(),
                lag,
            })
        }
        StaticTone(key) => {
            repeated()?;
            static_readback(takes, key, fs, retain_auto_curves)
        }
        Grid(key) => {
            repeated()?;
            let source = double(pre);
            let observed = takes.iter().map(|x| double(&x.post)).collect::<Vec<_>>();
            let inputs = [0usize, 1, 2].map(|i| grid::GridTake {
                capture_id: takes[i].id().get().into(),
                recipe_id: recipe.recipe_id.get().into(),
                pre: &source,
                post: &observed[i],
                quiet_post: None,
            });
            let mut point = grid::level_frequency_point(key, fs, inputs).ok()?;
            // A point is one number only if the level had come to rest in every
            // take. AUTO and SIGNAL judge it the same way.
            let posts = [&observed[0], &observed[1], &observed[2]];
            grid::judge_gain(&mut point, [&source; 3], posts.map(Vec::as_slice), fs);
            Some(Reading::Grid(point))
        }
        PairProjection(kind, peak) => {
            repeated()?;
            Some(Reading::Excess(external::pair(takes, rate, kind, peak)))
        }
        FoldProjection { peak, ceiling } => {
            repeated()?;
            Some(Reading::Excess(external::folds(takes, rate, peak, ceiling)))
        }
        Imd { kind, peak } => {
            if treatments != [Main, LowerCarrier, UpperCarrier, Direct] {
                return None;
            }
            external::qualified_pair(takes, rate, peak, kind, c)
        }
        Fold {
            bin,
            order,
            peak,
            ceiling,
        } => {
            if treatments != [Direct, Main, Oversampled] {
                return None;
            }
            external::qualified_fold(takes, rate, bin, order, peak, ceiling, c)
        }
        Matrix {
            basis,
            peak,
            ceiling,
            determinant,
        } => {
            let [a, b] = takes else {
                return None;
            };
            group_matrix(
                a,
                b,
                stereo::StereoSweepPlan::prepare(basis, rate, peak, ceiling).ok()?,
                c.detection_floor?,
                determinant,
            )
        }
        History { bin } => {
            if treatments
                != [
                    QuietHistory,
                    QuietHistory,
                    QuietHistory,
                    LoudHistory,
                    LoudHistory,
                    LoudHistory,
                ]
                || takes[0].plan.digest == takes[3].plan.digest
            {
                return None;
            }
            // The conditioning signal is intentionally different. Compare and
            // measure the immutable tone after it, preserving the entire proof.
            let skip = 2usize.checked_mul(rate as usize)?;
            if n != skip + rate as usize
                || takes
                    .iter()
                    .any(|x| x.source().get(skip..) != pre.get(skip..))
                || takes[..3]
                    .iter()
                    .any(|x| x.source()[..skip].iter().any(|&v| v != 0.))
                || takes[3..]
                    .iter()
                    .any(|x| x.source()[..skip].iter().all(|&v| v == 0.))
            {
                return None;
            }
            let observe =
                |i: usize| history_observation(&takes[i], recipe.recipe_id.get().into(), bin);
            for group in takes.as_chunks::<3>().0 {
                same_path_takes([group[0].pilot, group[1].pilot, group[2].pilot]).ok()?;
                if group.iter().any(|x| x.plan.digest != group[0].plan.digest) {
                    return None;
                }
            }
            let verdict = history::classify_history(
                [observe(0)?, observe(1)?, observe(2)?],
                [observe(3)?, observe(4)?, observe(5)?],
            );
            (!matches!(verdict, history::HistoryVerdict::Unknown))
                .then_some(Reading::History(verdict))
        }
        Harmonics { bin, orders } => {
            if treatments != [Main, Floor] || takes[1].source().iter().any(|&x| x != 0.) {
                return None;
            }
            let a = tone::analyze_captured_tone(
                &double(pre),
                &double(post),
                Some(&double(&takes[1].post)),
                fs,
                bin as usize,
            )
            .ok()?;
            Some(Reading::Harmonics(
                harmonics::coherent_harmonics(post, rate, bin, orders, c.harmonic_floor?)?,
                a,
            ))
        }
        LowTake(family) => {
            repeated()?;
            Some(Reading::LowTake(family))
        }
        _ if treatments != [Main] => None,
        Impulse { hold } => {
            let at = pre.iter().position(|x| *x != 0.)?;
            if at < hold || n.checked_sub(at)? <= hold || pre[at + 1..].iter().any(|&x| x != 0.) {
                return None;
            }
            time::impulse_response(&double(post), fs, hold)
                .ok()
                .map(Reading::Impulse)
        }
        GroupDelay { band } => {
            if pre.iter().filter(|&&x| x != 0.).count() != 1 {
                return None;
            }
            group::impulse_group_delay(post, rate, band, c.detection_floor?)
                .map(Reading::GroupDelay)
        }
        Step {
            edge,
            plateau,
            hold,
        } => {
            if edge < plateau || n.checked_sub(edge)? < plateau || plateau == 0 {
                return None;
            }
            let baseline = average(&post[edge - plateau..edge])?;
            let target = average(&post[n - plateau..])?;
            let before = double(&post[edge - plateau..edge]);
            if !time::step_change_resolved(&before, &double(&post[n - plateau..])) {
                return None;
            }
            time::step_or_burst_response(&double(&post[edge..]), fs, baseline, target, hold)
                .ok()
                .map(Reading::Step)
        }
        Static { aperture } => {
            dynamics::read_static_step(pre, post, aperture, rate, c.envelope_floor_dbfs?)
                .map(Reading::Static)
        }
        Dynamics { aperture, step } => {
            let floor = c.envelope_floor_dbfs?;
            if step >= n {
                return None;
            }
            let start = stable_gain(t, 0..step, aperture, floor)?;
            let end = stable_gain(t, step..n, aperture, floor)?;
            let a = envelope(&pre[step..], aperture as usize)?;
            let b = envelope(&post[step..], aperture as usize)?;
            let ratios = a
                .iter()
                .zip(&b)
                .map(|(&x, &y)| (y / x) as f32)
                .collect::<Vec<_>>();
            let estimate = dynamics::measure_gain_step_timing(
                &ratios,
                start as f32,
                end as f32,
                aperture,
                rate,
            )?;
            let fit =
                transition::gain_transition(&a, &b, f64::from(aperture) / fs, start, end).ok()?;
            Some(Reading::Dynamics(estimate, fit))
        }
        Level => {
            let (sent, returned) = levels(t, rate)?;
            Some(Reading::Level { sent, returned })
        }
        Hardware {
            baseline,
            context,
            id,
        } => {
            if context.sample_rate_hz != rate || baseline.calibration_id() != id.get() {
                return None;
            }
            let gain = response::static_gain(pre, post).ok()?;
            baseline
                .level(context, gain.input_rms_dbfs, gain.output_rms_dbfs)
                .ok()
                .map(Reading::Hardware)
        }
        Decay { arrival } => {
            if pre.iter().filter(|&&x| x != 0.).count() != 1 {
                return None;
            }
            decay::energy_decay(&double(post), arrival, fs, c.relative_decay_floor)
                .ok()
                .map(Reading::Decay)
        }
        Cpu => timing(t, c.timing.as_ref()?).map(Reading::Cpu),
    }
}
