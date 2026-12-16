//! POST-only product construction. Native observations are checked against
//! both identity/format rows before allocating a waveform or either RT port.
use super::{KirinSignalTrialOwner, SignalTrialParts};
use crate::measure_display_ffi::post_capture::{
    self, FinishedPostCapture, PostCapturePoll, PostCaptureReader, PostCaptureSpec,
};
use kirin_measure::{
    measure_export::{self, Plan, SignalKind, Source},
    measure_probe_delay::estimate_pilot_delay_with_bin,
    measure_probe_gate::{
        qualification::{approved_probe_pair, ExactHost, ProbeCallbackFormat, ProbePrecision, QualifiedProbeFormat},
        ProbeRenderClock, ProbeRunBinding, ProbeSpanExpectation, Route, Wrapper,
    },
    measure_probe_signal::ProbeTable,
    measure_probe_stages::{ProbeStages, RouteReview, StageState, VerdictEvidence, WitnessObservation},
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
#[path = "measure_product_load.rs"]
mod load;
#[path = "measure_product_handoff.rs"]
mod handoff;
#[path = "measure_product_program.rs"]
mod program;
#[path = "measure_product_spectral.rs"]
mod spectral;
use handoff::{build_capture, Phase, Schedule};

include!("measure_product_capture.rs");

// Both endpoint identities are independently valid. A measurement and every
// successor/AUTO record use the explicitly selected PRE storage namespace.
fn measure_pair_storage_project(pair: &Pair) -> Option<&str> {
    let pre = read(&pair.pre.project)?;
    let post = read(&pair.post.project)?;
    (kirin_measure::is_path_safe_component(pre) && kirin_measure::is_path_safe_component(post)).then_some(pre)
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
    let admission = match approved_probe_pair(route, pre_host, a, post_host, z) {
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
        if previous.binding.trial().route != route || previous.limit != limit || previous.automatic != automatic {
            return None;
        }
        if let Some(deadline) = previous.phase.repeat_until {
            let seq = previous.phase.press?;
            if Instant::now() >= deadline || !previous.phase.armed
                || !stages.bind_adjacent_step(previous.binding.trial(), seq.get()) { return None; }
            phase.press = Some(seq);
            phase.repeat_until = Some(deadline);
        }
        phase.origin = previous.phase.origin;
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
    let binding = ProbeRunBinding::new(ticket, trial);
    if let Schedule::Safety(Some(q)) = &phase.schedule {
        q.validate(spec)?;
    }
    build_capture(*spec, admission, binding, stages, table, phase, owner, limit, automatic)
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
    if bytes as usize != size_of::<Prepared>() || spec.is_null() || !spec.is_aligned() {
        return ptr::null_mut();
    }
    catch_unwind(AssertUnwindSafe(|| {
        let spec = unsafe { &*spec };
        let plan = match automatic {
            0 if request_size as usize == size_of::<program::Descriptor>() && !request.is_null() && request.is_aligned() => {
                let Some(plan) = (unsafe { &*request }).resolve(spec, limit) else {
                    return ptr::null_mut();
                };
                Some(plan)
            }
            1 => None,
            _ => return ptr::null_mut(),
        };
        let mut why = 0;
        let trial = prepare(spec, limit, automatic, None, plan, &mut why);
        if !diagnostic.is_null() {
            // Caller owns the byte on the same control stack.
            unsafe { diagnostic.write(why) };
        }
        let Some(mut trial) = trial else { return ptr::null_mut() };
        match qualified_repeat {
            0 => (),
            1 if spec.pair.pre.route == 1 && spec.pair.post.route == 1
                && spec.pair.pre.topology != 0 && spec.pair.pre.topology == spec.pair.post.topology => {
                let Some(data) = trial.product.as_mut() else { return ptr::null_mut() };
                data.phase.repeat_until = Some(Instant::now() + Duration::from_secs(180));
            }
            _ => return ptr::null_mut(),
        }
        Box::into_raw(trial)
    }))
    .unwrap_or(ptr::null_mut())
}

/// # Safety
/// Exclusive non-RT control path. Return only a sealed interval. This is
/// neither permission to output nor a claim that a leak witness exists.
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
        if begin.is_null() || end.is_null() || begin == end || data.start < 0 || data.end <= data.start {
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

fn next_stage(
    owner: &mut KirinSignalTrialOwner,
    next: &Prepared,
    observation: WitnessObservation,
    body_press: u64,
) -> Option<Box<KirinSignalTrialOwner>> {
    if owner.control.stopped {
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
    let relative = pair.pre.host.clock_source == kirin_measure::CaptureClockSource::StoppedPair as u8;
    if (observation == WitnessObservation::Unsynchronised && !relative)
        || (observation == WitnessObservation::Quiet && relative)
    {
        return None;
    }
    let repeat = p.phase.repeat_until.is_some();
    let review = observation.review(
        (pair.pre.route, pair.pre.topology),
        (pair.post.route, pair.post.topology),
        repeat,
    );
    if p.phase.pending_body.is_some() {
        let current = owner.product.as_mut()?;
        let (stages, original, since) = current.phase.pending_body.take()?;
        let elapsed = since.elapsed();
        if review != RouteReview::RequirePress || repeat || original != observation
            || elapsed < Duration::from_secs(1) || elapsed >= Duration::from_secs(180)
            || !matches!(current.phase.schedule, Schedule::Safety(_))
        {
            return None;
        }
        return current.handoff(stages, next, review, Some(body_press));
    }
    if body_press != 0 { return None; }
    let capture = p.capture.as_ref()?;
    if capture.binding() != p.binding || capture.capture_id().get() != p.spec.pair.take {
        return None;
    }
    let peak = |pcm: &[f32]| pcm.iter().try_fold(0_f32, |m, s| s.is_finite().then_some(m.max(s.abs())));
    let source = peak(p.table.samples())?;
    let observed = peak(capture.samples()?)?;
    let gain = 20.0 * (observed / source).log10();
    let proof = VerdictEvidence {
        trial: p.binding.trial(),
        reached_exact_post: p.observed_delay.map(|_| true),
        // Quiet requires independent, uninterrupted, current coverage.
        // Structural absence is carried separately from the legacy evidence.
        heard_by_other_instance: observation.measured_leak(),
        peak_gain_db: gain.is_finite().then_some(gain),
    };
    let (limit, automatic) = (p.limit, p.automatic);
    let action = p.phase.press?.get();
    if !p.phase.armed { return None; }
    let stages = owner.take_returned_pre()?.conclude_product(proof, observation, action)?;
    if owner.product.as_ref()?.phase.origin.changed
        || matches!(review, RouteReview::Stop(_))
        || (repeat && review != RouteReview::VerifiedRepeat)
        || !matches!(observation, WitnessObservation::Quiet | WitnessObservation::Unobserved | WitnessObservation::Unsynchronised)
        || !gain.is_finite()
        || gain >= 20.0
        || proof.reached_exact_post != Some(true)
    {
        return None;
    }
    let current = owner.product.as_mut()?;
    if automatic == 1 && matches!(current.phase.schedule, Schedule::Safety(_)) && current.phase.journey.is_none() {
        current.phase.journey = Some(auto::Journey::begin(current, gain)?);
    }
    if stages.state() == StageState::Complete {
        if matches!(current.phase.schedule, Schedule::Safety(_)) && review == RouteReview::RequirePress {
            current.phase.pending_body = Some((stages, observation, Instant::now()));
            return None;
        }
        return current.handoff(stages, next, review, None);
    }
    let StageState::AwaitingPress(trial) = stages.state() else {
        return None;
    };
    let Schedule::Safety(program) = std::mem::replace(&mut current.phase.schedule, Schedule::Revoked) else {
        return None;
    };
    if trial.route != proof.trial.route || trial.ordinal != proof.trial.ordinal.checked_add(1)? {
        return None;
    }
    // Prepared only. A new safety step is not armed on a first-time route
    // until another explicit action is bound to this new generation.
    prepare(next, limit, automatic, Some((stages, current)), program, &mut 0)
}

/// # Safety
/// Exclusive POST caller, after both RT ports have quiesced, on the same
/// exact route. Never return a C++ handle to the PRE binary.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_product_next(
    owner: *mut KirinSignalTrialOwner,
    spec: *const Prepared,
    bytes: u32,
    observation: u8,
    body_press: u64,
) -> *mut KirinSignalTrialOwner {
    if bytes as usize != size_of::<Prepared>() || spec.is_null() || !spec.is_aligned() || owner.is_null() {
        return ptr::null_mut();
    }
    catch_unwind(AssertUnwindSafe(|| {
        if unsafe { super::native::kirin_hypha_signal_trial_reclaimed(owner) } == 0 {
            return ptr::null_mut();
        }
        next_stage(
            unsafe { &mut *owner },
            unsafe { &*spec },
            WitnessObservation::from_wire(observation),
            body_press,
        )
        .map_or(ptr::null_mut(), Box::into_raw)
    }))
    .unwrap_or(ptr::null_mut())
}

/// # Safety
/// Exclusive service path, after reclamation. This is a terminal reason,
/// never a substitute for a valid read, an authorisation or a delay value.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_product_marker_changed(owner: *const KirinSignalTrialOwner) -> bool {
    (unsafe { owner.as_ref() }).and_then(|o| o.product.as_ref())
        .is_some_and(|p| p.phase.origin.changed)
}

/// # Safety
/// The previously reclaimed pilot remains inactive while the POST UI
/// requests a separate action. Only the owning POST service may call.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_product_waiting(owner: *const KirinSignalTrialOwner) -> bool {
    let Some(o) = (unsafe { owner.as_ref() }) else { return false; };
    !o.control.stopped && o.product.as_ref()
        .and_then(|p| p.phase.pending_body.as_ref())
        .is_some_and(|(_, _, t)| t.elapsed() < Duration::from_secs(180))
}

/// # Safety
/// POST's exclusive service path. UI reporting never grants permission.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_product_stage(
    owner: *const KirinSignalTrialOwner,
    ordinal: *mut u8,
    limit: *mut i16,
) -> bool {
    if ordinal.is_null() || limit.is_null() || !limit.is_aligned() {
        return false;
    }
    let Some(data) = (unsafe { owner.as_ref() }).and_then(|o| o.product.as_ref()) else {
        return false;
    };
    let trial = data.binding.trial();
    unsafe {
        ordinal.write(trial.ordinal);
        limit.write(trial.peak_cdbfs);
    }
    true
}

#[cfg(test)]
mod stopped_pair_checks {
    use super::*;
    use kirin_measure::CaptureClockSource as Basis;

    #[test]
    fn pair_axis_is_not_a_native_stamp() {
        assert_eq!(Basis::from_abi(4), Basis::Unknown);
        assert_eq!(Basis::from_probe_abi(4), Basis::StoppedPair);
        assert_eq!(Basis::from_probe_abi(2), Basis::AudioRenderTimeline);
        assert_eq!(Basis::from_probe_abi(1), Basis::Unknown);
        assert_eq!(Basis::StoppedPair.as_str(), None);
        let clock = ProbeRenderClock { source: Basis::StoppedPair, clock_id: 7, epoch: 11, position: 0 };
        assert_eq!(clock.end(512), Some(512));
        for invalid in [
            ProbeRenderClock { clock_id: 0, ..clock },
            ProbeRenderClock { epoch: 0, ..clock },
            ProbeRenderClock { position: -1, ..clock },
            ProbeRenderClock { position: i64::MAX, ..clock },
            ProbeRenderClock { source: Basis::Unknown, ..clock },
            ProbeRenderClock { source: Basis::ProjectTimeline, ..clock },
        ] {
            assert_eq!(invalid.end(512), None);
        }
    }

    #[test]
    fn winning_bins_remain_distinct_even_when_interpolated_lags_tie() {
        for (initial, subsequent) in [(100_usize, 101_usize), (101, 100)] {
            let interpolated = |bin| bin as f64 + if bin == 100 { 0.5 } else { -0.5 };
            assert_eq!(interpolated(initial), interpolated(subsequent));
            for channel in 0..2 {
                let mut origin = handoff::MarkerOrigin::default();
                let original = [Some(initial), Some(initial)];
                assert!(origin.check(true, original));
                for _ in 0..4 { assert!(origin.check(false, original)); }
                let mut shifted = original;
                shifted[channel] = Some(subsequent);
                assert!(!origin.check(false, shifted));
                assert!(origin.changed);
                assert!(!origin.check(false, original));
            }
        }
    }

    #[test]
    fn unproven_or_replaced_first_mark_is_never_a_baseline() {
        let mono = [Some(0), None];
        let mut missing = handoff::MarkerOrigin::default();
        assert!(!missing.check(false, mono));
        assert!(!missing.check(true, mono));
        let mut fresh = handoff::MarkerOrigin::default();
        assert!(fresh.check(true, mono));
        assert!(fresh.check(false, mono));
        assert!(!fresh.check(true, mono));
        assert!(fresh.changed);
    }
}

#[cfg(test)]
#[path = "measure_pair_storage_tests.rs"]
mod measure_pair_storage_tests;
