//! POST-only product construction. Native observations are checked against
//! both identity/format rows before allocating a waveform or either RT port.
use super::super::post::{DrainObservation, ShortWindow};
use super::{KirinSignalTrialOwner, SignalTrialParts};
use crate::measure_display_ffi::post_capture::{
    self, FinishedPostCapture, PostCapturePoll, PostCaptureReader, PostCaptureSpec,
};
use kirin_measure::{
    measure_export::{self, Plan, SignalKind, Source},
    measure_probe_delay::{
        estimate_pilot_delay_with_bin, estimate_whole_mark_delay_with_bin, DelayError,
    },
    measure_probe_gate::{
        qualification::{
            approved_probe_pair_for_mode, ExactHost, ProbeCallbackFormat, ProbePrecision,
            QualifiedProbeFormat,
        },
        ProbeRenderClock, ProbeRunBinding, ProbeSpanExpectation, Route, Wrapper,
    },
    measure_probe_signal::ProbeTable,
    measure_probe_stages::{
        Carry, ProbeStages, RouteReview, StageState, VerdictEvidence, WitnessObservation,
    },
    measure_result_owner::{MeasureResultOwner, MeasureRunContext},
};
use std::{
    mem::size_of,
    num::NonZeroU64,
    panic::{catch_unwind, AssertUnwindSafe},
    ptr,
    sync::{
        atomic::{AtomicBool, AtomicU64},
        Arc,
    },
    time::{Duration, Instant},
};

#[path = "measure_product_auto.rs"]
mod auto;
#[path = "measure_product_body.rs"]
mod body;
#[path = "measure_product_handoff.rs"]
mod handoff;
#[path = "measure_product_load.rs"]
mod load;
#[path = "measure_product_native_return.rs"]
mod native_return;
use native_return::{reference_gain_db, return_gain_db};
#[path = "measure_product_added.rs"]
mod added;
#[path = "measure_product_dense.rs"]
mod dense;
#[path = "measure_product_pilot_content.rs"]
mod pilot_content;
#[path = "measure_product_program.rs"]
mod program;
#[path = "measure_product_spectral.rs"]
mod spectral;
#[path = "measure_product_status.rs"]
mod status;
use handoff::{build_capture, next_stage, Phase, Schedule, CARRY_LIMIT};

include!("measure_product_capture.rs");

// Both identities are valid; every record uses the selected PRE storage namespace.
fn measure_pair_storage_project(pair: &Pair) -> Option<&str> {
    let pre = read(&pair.pre.project)?;
    let post = read(&pair.post.project)?;
    (kirin_measure::is_path_safe_component(pre) && kirin_measure::is_path_safe_component(post))
        .then_some(pre)
}

fn prepare(
    spec: &Prepared,
    limit: i16,
    automatic: u8,
    next: Option<(ProbeStages, &mut ProductCapture)>,
    program: Option<body::FixedProgram>,
    diagnosis: &mut u8,
) -> Option<Box<KirinSignalTrialOwner>> {
    *diagnosis = 1;
    let p = &spec.pair;
    let pre = &p.pre;
    let post = &p.post;
    if pre.host.device_identity == 0
        || pre.host.device_identity != post.host.device_identity
        || pre.host.clock_source != post.host.clock_source
        || automatic > 1
        || pre.post != 0
        || post.post != 1
        || !(-6000..=0).contains(&limit)
        || pre.process != std::process::id()
        || pre.process != post.process
        || read(&pre.build)? != read(&post.build)?
        || read(&pre.instance)? == read(&post.instance)?
        || measure_pair_storage_project(p).is_none()
    {
        return None;
    }
    *diagnosis = 2;
    NonZeroU64::new(p.take)?;
    NonZeroU64::new(p.clock)?;
    NonZeroU64::new(p.run)?;
    let route = Route {
        plan: p.plan,
        prepare_epoch: spec.preparation,
        exact_pair: p.generation,
    };
    *diagnosis = 3;
    let (pre_host, a) = pre.host.observed()?;
    let (post_host, z) = post.host.observed()?;
    let admission = match approved_probe_pair_for_mode(automatic, route, pre_host, a, post_host, z)
    {
        Some(value) => value,
        None => {
            *diagnosis = if route.plan == 0 || route.prepare_epoch == 0 || route.exact_pair == 0 {
                2
            } else if !pre_host.matches(post_host) {
                4
            } else if !a.format.matches(z.format) {
                5
            } else {
                6
            };
            return None;
        }
    };
    *diagnosis = 0;
    let (mut stages, prior) = match next {
        Some((value, old)) => (value, Some(old)),
        None => (ProbeStages::prepare(route, limit)?, None),
    };
    let StageState::AwaitingPress(trial) = stages.state() else {
        return None;
    };
    let format = a.format;
    let rate = format.rate_hz;
    let table = Arc::new(ProbeTable::safety_mark_offline(rate, trial.peak_cdbfs).ok()?);
    let frames = u64::try_from(table.samples().len()).ok()?;
    if frames * 5 != u64::from(rate) || table.samples().len() != table.sync_frames() {
        return None;
    }
    let mut phase = Phase::new(Schedule::Safety(program));
    let (owner, ticket) = if let Some(previous) = prior {
        if previous.binding.trial().route != route
            || previous.limit != limit
            || previous.automatic != automatic
        {
            return None;
        }
        phase.carry = previous.phase.carry;
        let past = previous.binding.trial();
        if phase.carry.reaches_past(past.ordinal, limit) {
            let (seq, deadline) = (previous.phase.press?, previous.phase.carry_until?);
            if Instant::now() >= deadline
                || !previous.phase.armed
                || !stages.bind_adjacent_step(past, seq.get(), phase.carry)
            {
                return None;
            }
            phase.press = Some(seq);
            phase.carry_until = Some(deadline);
        }
        phase.origin = previous.phase.origin;
        phase.noise = previous.phase.noise;
        phase.auto_plan = previous.phase.auto_plan;
        phase.signal_export = previous.phase.signal_export;
        phase.journey = previous.phase.journey.take();
        (Arc::clone(&previous._owner), previous.binding.ticket())
    } else {
        let mut owner = MeasureResultOwner::new()?;
        let ticket = owner.begin(MeasureRunContext {
            project_hash: measure_pair_storage_project(p)?.to_owned(),
            pre_instance_id: read(&pre.instance)?.to_owned(),
            post_instance_id: read(&post.instance)?.to_owned(),
            wrapper: match format.wrapper {
                Wrapper::Au => measure_export::Wrapper::Au,
                Wrapper::Vst3 => measure_export::Wrapper::Vst3,
                Wrapper::Aax => measure_export::Wrapper::Aax,
            },
            sample_rate_hz: rate,
            buffer_frames: format.buffer_frames,
            source: Source::Signal,
            plan: Plan {
                id: format!("safety-{}-{}-{}", p.plan, p.run, p.take),
                signal: Some(SignalKind::Sweep),
                seed: None,
                levels_dbfs: vec![f64::from(trial.peak_cdbfs) / 100.0],
                frequencies_hz: vec![],
                step_frames: vec![],
                sync_prefix: None,
                duration_samples: frames,
                repeats: 1,
                delay_samples: None,
                calibration_id: None,
            },
        })?;
        (Arc::new(owner), ticket)
    };
    let (owner, ticket) = auto::resume::adopt(spec, limit, &mut phase.journey, (owner, ticket))?;
    let binding = ProbeRunBinding::new(ticket, trial);
    if let Schedule::Safety(Some(q)) = &phase.schedule {
        q.validate(spec)?;
    }
    let pair = build_capture(
        *spec, admission, binding, stages, table, phase, owner, limit, automatic,
    )?;
    handoff::protect(pair, p.run, diagnosis)
}

/// # Safety
/// Called off RT by the product registry in this same module. The input is
/// one valid immutable PreparedRun. All returned storage stays in POST.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_product_prepare_diagnostic_v1(
    spec: *const Prepared,
    bytes: u32,
    limit: i16,
    automatic: u8,
    request: *const program::Descriptor,
    request_size: u32,
    qualified_repeat: u8,
    diagnostic: *mut u8,
) -> *mut KirinSignalTrialOwner {
    catch_unwind(AssertUnwindSafe(|| {
        if bytes as usize != size_of::<Prepared>() || spec.is_null() || !spec.is_aligned() {
            return ptr::null_mut();
        }
        let spec = unsafe { &*spec };
        let mut signal_export = None;
        let (mut auto_plan, mut continues) = (Default::default(), false);
        let plan = match automatic {
            0 if request_size as usize == size_of::<program::Descriptor>()
                && !request.is_null()
                && request.is_aligned() =>
            {
                let descriptor = unsafe { *request };
                let Some(plan) = descriptor.resolve(spec, limit) else {
                    return ptr::null_mut();
                };
                // Every SIGNAL plan that resolved can be saved once it has a value.
                signal_export = plan.schedule.first().map(|t| (descriptor, t.digest));
                Some(plan)
            }
            // AUTO takes only its list choice from the request.
            1 if request_size as usize == size_of::<program::Descriptor>()
                && !request.is_null()
                && request.is_aligned() =>
            {
                let Some(chosen) = (unsafe { *request }).auto_plan() else {
                    return ptr::null_mut();
                };
                (auto_plan, continues) = (chosen, unsafe { *request }.resumes());
                None
            }
            _ => return ptr::null_mut(),
        };
        let mut why = 0;
        let _continued = auto::resume::Wanted::arm(continues).list(auto_plan);
        let trial = prepare(spec, limit, automatic, None, plan, &mut why);
        if !diagnostic.is_null() {
            // Caller owns the byte on the same control stack.
            unsafe { diagnostic.write(why) };
        }
        let Some(mut trial) = trial else {
            return ptr::null_mut();
        };
        if let Some(p) = trial.product.as_mut() {
            p.phase.signal_export = signal_export;
            p.phase.auto_plan = auto_plan;
        }
        match qualified_repeat {
            0 => (),
            1 if spec.pair.pre.route == 1
                && spec.pair.post.route == 1
                && spec.pair.post.wired == 1
                && spec.pair.pre.topology != 0
                && spec.pair.pre.topology == spec.pair.post.topology =>
            {
                let Some(data) = trial.product.as_mut() else {
                    return ptr::null_mut();
                };
                data.phase.carry = Carry::Whole;
                data.phase.carry_until = Some(Instant::now() + CARRY_LIMIT);
            }
            _ => return ptr::null_mut(),
        }
        Box::into_raw(trial)
    }))
    .unwrap_or(std::ptr::null_mut())
}

/// # Safety
/// Exclusive non-RT control path. Return only a sealed interval, never
/// permission to output or a claim that a leak witness exists.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_product_window(
    owner: *const KirinSignalTrialOwner,
    begin: *mut i64,
    end: *mut i64,
) -> bool {
    catch_unwind(AssertUnwindSafe(|| {
        let Some(data) = (unsafe { owner.as_ref() })
            .and_then(|o| o.product.as_ref())
            .and_then(|p| p.capture.as_ref())
            .and_then(|c| c.host_span())
        else {
            return false;
        };
        if begin.is_null()
            || end.is_null()
            || begin == end
            || data.start < 0
            || data.end <= data.start
        {
            return false;
        }
        unsafe {
            begin.write(data.start);
            end.write(data.end);
        }
        true
    }))
    .unwrap_or(false)
}

fn following(
    owner: &mut KirinSignalTrialOwner,
    next: &Prepared,
    observation: WitnessObservation,
    diagnosis: &mut u8,
) -> Option<Box<KirinSignalTrialOwner>> {
    if owner.control.stopped || kirin_measure::measure_cancel::cancelled() {
        return None;
    }
    let p = owner.product.as_ref()?;
    let mut compare = p.spec;
    if compare.pair.run >= next.pair.run || compare.pair.take >= next.pair.take {
        return None;
    }
    compare.pair.run = next.pair.run;
    compare.pair.take = next.pair.take;
    if &compare != next {
        return None;
    }
    let pair = &p.spec.pair;
    // A positive-only observer may accompany only a genuinely stopped
    // VST3 pair. It must never weaken a native-clock witness requirement.
    let relative =
        pair.pre.host.clock_source == kirin_measure::CaptureClockSource::StoppedPair as u8;
    if (observation == WitnessObservation::Unsynchronised && !relative)
        || (observation == WitnessObservation::Quiet && relative)
    {
        return None;
    }
    let repeat = p.phase.carry == Carry::Whole;
    let review = observation.review(
        (pair.pre.route, pair.pre.topology),
        (pair.post.route, pair.post.topology),
        repeat,
    );
    // A finished list asks for no successor; that is not an end with a reason.
    let finished = matches!(p.phase.schedule, Schedule::Finished(_));
    let capture = p.capture.as_ref()?;
    if capture.binding() != p.binding || capture.capture_id().get() != p.spec.pair.take {
        return None;
    }
    // The route's own master Hypha looked for the user, at the quietest pilot.
    // Every later pilot must keep that same proof, or the whole run stops.
    let proven = observation == WitnessObservation::Quiet
        && pair.pre.route == 1
        && pair.post.wired == 1
        && pair.pre.topology != 0
        && (pair.pre.route, pair.pre.topology) == (pair.post.route, pair.post.topology);
    let looks_itself =
        proven && matches!(p.phase.schedule, Schedule::Safety(_)) && p.binding.trial().ordinal == 1;
    let Some(gain) = return_gain_db(&p.table, capture.samples()?) else {
        super::end_cause::note_missing_return(owner, finished);
        return None;
    };
    let proof = VerdictEvidence {
        trial: p.binding.trial(),
        reached_exact_post: p.observed_delay.map(|_| true),
        // Quiet requires independent, uninterrupted, current coverage.
        // Structural absence is carried separately from the legacy evidence.
        heard_by_other_instance: observation.measured_leak(),
        peak_gain_db: gain.is_finite().then_some(gain),
    };
    let (limit, automatic, action) = (p.limit, p.automatic, p.phase.press?.get());
    if !p.phase.armed {
        return None;
    }
    let stages = owner
        .take_returned_pre()?
        .conclude_product(proof, observation, action)?;
    let origin = owner.product.as_ref()?.phase.origin;
    let why = super::end_cause::refused_return(
        origin.delay_moved(),
        origin.changed,
        gain,
        proof.reached_exact_post,
    );
    if owner.product.as_ref()?.phase.origin.changed
        || matches!(review, RouteReview::Stop(_))
        || (repeat && review != RouteReview::VerifiedRepeat)
        || !matches!(
            observation,
            WitnessObservation::Quiet
                | WitnessObservation::Unobserved
                | WitnessObservation::Unsynchronised
        )
        || !gain.is_finite()
        || gain >= 20.0
        || proof.reached_exact_post != Some(true)
    {
        owner.control.note_end(why);
        return None;
    }
    let current = owner.product.as_mut()?;
    if looks_itself {
        current.phase.carry = Carry::Whole;
    }
    if automatic == 1
        && matches!(current.phase.schedule, Schedule::Safety(_))
        && current.phase.journey.is_none()
    {
        current.phase.journey = Some(auto::Journey::begin(current, gain)?);
    } else if automatic == 1 && matches!(current.phase.schedule, Schedule::Safety(_)) {
        let journey = current.phase.journey.take()?;
        current.phase.journey = Some(journey.referenced(current, gain)?);
    }
    if stages.state() == StageState::Complete {
        return current.handoff(stages, next, review, diagnosis);
    }
    let StageState::AwaitingPress(trial) = stages.state() else {
        return None;
    };
    let Schedule::Safety(program) =
        std::mem::replace(&mut current.phase.schedule, Schedule::Revoked)
    else {
        return None;
    };
    if trial.route != proof.trial.route || trial.ordinal != proof.trial.ordinal.checked_add(1)? {
        return None;
    }
    // Prepared only: past the look at the master, a first-time route waits for its second press.
    prepare(
        next,
        limit,
        automatic,
        Some((stages, current)),
        program,
        diagnosis,
    )
}
#[path = "measure_signal_product_cancel.rs"]
mod cancellable;
include!("measure_signal_product_next_part.rs");

#[cfg(test)]
#[path = "measure_signal_product_stopped_tests.rs"]
mod stopped_pair_checks;

#[cfg(test)]
#[path = "measure_signal_product_body_flow_tests.rs"]
mod body_flow_tests;

#[cfg(test)]
#[path = "measure_pair_storage_tests.rs"]
mod measure_pair_storage_tests;
