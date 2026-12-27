//! Only a completed route may hand off to the immutable body schedule.
//! Successors retain the same ownership ticket and original user action.
//! No fresh UI press is manufactured here.
use super::super::end_cause;
use super::{
    body::{FixedProgram, Series},
    post_capture, Arc, AtomicBool, AtomicU64, Duration, Instant, KirinSignalTrialOwner,
    MeasureResultOwner, NonZeroU64 as Id, PostCaptureSpec, Prepared, ProbeRunBinding, ProbeStages,
    ProbeTable, ProductCapture, SignalTrialParts, StageState,
};
use crate::measure_display_ffi::recipes::ObservedMetrics;
use kirin_measure::{
    measure_probe_delay::same_path_samples,
    measure_probe_gate::qualification::{approved_probe_pair_for_mode, ApprovedProbeRoute},
    measure_probe_write::WrittenProbeSpan,
};

#[path = "measure_product_origin.rs"]
mod origin;
pub(super) use origin::MarkerOrigin;
#[path = "measure_product_file.rs"]
mod file;
pub(super) use file::{metrics, sweep_alignment};
use kirin_measure::measure_auto_inventory::session::{
    bundle::file::{Part, Receipt},
    AutoPlan,
};

// Boxing would allocate at each stage handoff; the schedule is moved by mem::replace, not copied.
#[allow(clippy::large_enum_variant)]
pub(super) enum Schedule {
    Safety(Option<FixedProgram>),
    Body(Series),
    Finished(ObservedMetrics),
    Revoked,
}

// One exact peak per measured channel, not a rounded interpolated lag.
pub(super) struct Phase {
    pub(super) auto_plan: AutoPlan, // chosen with the press; fixed for the journey
    pub(super) origin: MarkerOrigin,
    pub(super) noise: f32, // the chain's own, measured before the first test sound
    pub(super) signal_export: Option<(super::program::Descriptor, [u8; 32])>,
    pub(super) schedule: Schedule,
    pub(super) press: Option<Id>,
    pub(super) armed: bool,
    pub(super) carry: super::Carry,
    // Set with the press it bounds; a pilot that still waits for one has none.
    pub(super) carry_until: Option<Instant>,
    pub(super) span: Option<WrittenProbeSpan>,
    pub(super) journey: Option<Box<super::auto::Journey>>,
    pub(super) file_part: Option<Box<(Part, Receipt)>>,
    pub(super) report: Option<super::program::ResultPoint>,
    pub(super) dense_report: Option<Box<super::dense::DenseRead>>,
    pub(super) added_report: Option<Box<super::added::AddedRead>>,
}
impl Phase {
    pub(super) fn new(schedule: Schedule) -> Self {
        Self {
            auto_plan: AutoPlan::default(),
            schedule,
            origin: MarkerOrigin::default(),
            noise: 0.0,
            signal_export: None,
            press: None,
            armed: false,
            carry: super::Carry::default(),
            carry_until: None,
            span: None,
            journey: None,
            file_part: None,
            report: None,
            dense_report: None,
            added_report: None,
        }
    }
}

impl ProductCapture {
    pub(in super::super) fn read_reference(
        &mut self,
        pre: &super::super::PreparedSignalPre,
        post: &super::super::PreparedSignalPost,
    ) {
        if let Schedule::Body(series) = &mut self.phase.schedule {
            if !series.needs_floor() {
                return;
            }
            let reference = self.phase.span.as_ref().and_then(|written| {
                let capture = self.capture.as_ref()?;
                if capture.binding() != self.binding
                    || capture.capture_id().get() != self.spec.pair.take
                {
                    return None;
                }
                pre.paired_reference(
                    written,
                    post,
                    capture.sample_rate_hz(),
                    capture.host_span()?.start,
                )
            });
            series.set_floor(reference);
        }
    }

    pub(in super::super) fn bind_explicit(&mut self, seq: u64) -> bool {
        if self.phase.press.is_some()
            || !matches!(self.phase.schedule, Schedule::Safety(_))
            || seq == u64::MAX
            || seq == 0
        {
            return false;
        }
        let now = Instant::now();
        if now >= *self.phase.carry_until.get_or_insert(now + CARRY_LIMIT) {
            return false;
        }
        self.phase.press = Id::new(seq);
        self.phase.armed = true;
        true
    }

    pub(in super::super) fn poll_continuation(
        &mut self,
        control: &mut super::super::SignalTrialControl,
    ) {
        if self.phase.armed || control.stopped {
            return;
        }
        let now = Instant::now();
        let mut expires = now + Duration::from_secs(2);
        let command = match &self.phase.schedule {
            Schedule::Body(active) => {
                if let Some(deadline) = self.phase.carry_until {
                    if now >= deadline {
                        control.fail(end_cause::CONTINUATION_EXPIRED);
                        return;
                    }
                    expires = expires.min(deadline);
                }
                active.press()
            }
            Schedule::Safety(_) if self.phase.carry_until.is_some() => {
                let deadline = self.phase.carry_until.unwrap();
                if now >= deadline {
                    control.fail(end_cause::CONTINUATION_EXPIRED);
                    return;
                }
                if self.phase.press.is_none() {
                    return;
                } // never auto-start step 1
                expires = expires.min(deadline);
                self.phase.press
            }
            _ => return,
        };
        let Some(seq) = command else {
            control.fail(end_cause::CONTINUATION_LOST);
            return;
        };
        if !control.ready_to_press() {
            return;
        }
        // Different fresh PRE command, same bounded action. No route or
        // transport invalidation may carry authorization beyond this pair.
        if self.phase.press != Some(seq) || !control.arm_from_permit(seq, expires) {
            control.fail(end_cause::PRE_REJECTED);
            return;
        }
        self.phase.armed = true;
    }

    pub(super) fn continuation(&self) -> u64 {
        if matches!(self.phase.schedule, Schedule::Body(_)) || self.phase.carry_until.is_some() {
            self.phase.press.map_or(0, Id::get)
        } else {
            0
        }
    }

    pub(super) fn handoff(
        &mut self,
        mut stages: ProbeStages,
        next: &Prepared,
        review: super::RouteReview,
        diagnosis: &mut u8,
    ) -> Option<Box<KirinSignalTrialOwner>> {
        let prior = self.phase.press?;
        // Preparation and scheduling of the first body consume the same
        // bounded authorisation as the last pilot, even on a verified repeat.
        let first_body = matches!(self.phase.schedule, Schedule::Safety(_));
        let press = match &self.phase.schedule {
            Schedule::Safety(_) => {
                stages.take_body_action(self.binding.trial(), prior.get(), review)?
            }
            Schedule::Body(_) => prior,
            _ => return None,
        };
        if !self.phase.armed || stages.state() != StageState::Complete {
            return None;
        }
        let mut journey = self.phase.journey.take();
        if self.automatic == 1 {
            if !journey.as_ref()?.matches(self) {
                return None;
            }
        } else if journey.is_some() {
            return None;
        }
        let span = self.phase.span.take()?;
        let route = self.binding.trial().route;
        let (pre, a) = next.pair.pre.host.observed()?;
        let (post, z) = next.pair.post.host.observed()?;
        let admission = approved_probe_pair_for_mode(self.automatic, route, pre, a, post, z)?;
        let mut series = match std::mem::replace(&mut self.phase.schedule, Schedule::Revoked) {
            Schedule::Safety(program) => {
                let program = match (&mut journey, program) {
                    (Some(action), None) => action.next()??,
                    (None, Some(program)) => program,
                    _ => return None,
                };
                Series::begin(
                    program,
                    self.spec,
                    &admission,
                    self.binding,
                    stages,
                    span,
                    press,
                    review == super::RouteReview::RequirePress,
                )?
            }
            Schedule::Body(mut series) => {
                let capture = self.capture.take()?;
                let read =
                    series.consume(span, stages, capture, &self.table, &self.spec, self.drained)?;
                if !read || series.complete() {
                    let takes = series.sent();
                    let silent = series.silent_mask();
                    let metrics = if read {
                        series.finish(journey.is_some())
                    } else {
                        series.abandon();
                        None
                    };
                    if kirin_measure::measure_cancel::cancelled() {
                        return None;
                    }
                    if let Some(action) = &mut journey {
                        let super::auto::unread::Accepted {
                            mut report,
                            lags,
                            alignment,
                            auto_low,
                            preview,
                            limited_floor,
                        } = action.accept_or_skip(self, metrics, takes)?;
                        // Only UNREAD, whose value columns have no other meaning. Existing JSON reason remains.
                        if report.kind == 48 && (1..=3).contains(&silent) {
                            report.levels[2][4] = 10.;
                            report.levels[2][3] = f64::from(silent);
                        }
                        action.compressor.accept(&mut report);
                        if kirin_measure::measure_cancel::cancelled() {
                            return None;
                        }
                        let following = action.next()?;
                        if kirin_measure::measure_cancel::cancelled() {
                            return None;
                        }
                        #[cfg(test)]
                        super::cancellable::test_mark::after_last_check();
                        action.progress(&mut report, series.forecast_repeat_seconds())?;
                        if limited_floor && matches!(report.kind, 23 | 25 | 32..=35) {
                            report.gaps |= 32;
                        }
                        let trial_run = action.trial_run;
                        self.phase.file_part = action.accepted_rows().map(|part| {
                            let curves =
                                crate::measure_display_ffi::recipes::auto_result_curves::rows(
                                    preview,
                                    report.kind,
                                    report.ordinal,
                                    report.plan,
                                    report.receipt,
                                );
                            file::packet(
                                part.in_trial(trial_run).with_result_curves(curves),
                                &report,
                                lags,
                                alignment,
                                auto_low,
                            )
                        });
                        self.phase.dense_report = action
                            .ready_dense
                            .take()
                            .filter(|dense| dense.matches(&report));
                        self.phase.added_report = action
                            .ready_added
                            .take()
                            .filter(|added| added.matches(&report));
                        self.phase.report = Some(report);
                        if let Some(program) = following {
                            series.advance(program, &admission)?;
                        } else {
                            self.phase.journey = journey;
                            return None;
                        }
                    } else {
                        let mut metrics = metrics?;
                        if self.automatic == 0 {
                            metrics.limit_by_source();
                        }
                        self.phase.schedule = Schedule::Finished(metrics);
                        return None;
                    }
                }
                series
            }
            _ => return None,
        };
        let (stages, binding, table) = series.issue(*next, &admission)?;
        let short = series.short_window(&table);
        let mut phase = Phase::new(Schedule::Body(series));
        phase.origin = self.phase.origin;
        phase.noise = self.phase.noise;
        phase.signal_export = self.phase.signal_export;
        phase.auto_plan = self.phase.auto_plan;
        phase.press = Some(press);
        if first_body {
            phase.carry_until = Some(self.phase.carry_until?);
        }
        phase.journey = journey;
        let next_owner = build_capture(
            *next,
            admission,
            binding,
            stages,
            table,
            phase,
            Arc::clone(&self._owner),
            self.limit,
            self.automatic,
        )?;
        let next_owner = protect(next_owner, next.pair.run, diagnosis)?;
        if let Some(window) = short {
            next_owner.control.post_control.expect_short_window(window);
        }
        Some(next_owner)
    }
}

/// One press, and the pilots and body it covers, may start only this long.
pub(super) const CARRY_LIMIT: Duration = Duration::from_secs(180);

/// Every place is taken by a take that still protects an output.
const NO_PLACE: u8 = 7;

/// The take after this one, or why there is none.
pub(super) fn next_stage(
    owner: &mut KirinSignalTrialOwner,
    next: &Prepared,
    observation: super::WitnessObservation,
) -> Option<Box<KirinSignalTrialOwner>> {
    let mut diagnosis = 0;
    let node = super::following(owner, next, observation, &mut diagnosis);
    if node.is_none() && diagnosis == NO_PLACE {
        owner.control.note_end(end_cause::TOO_MANY_MUTED);
    }
    node
}

/// A take may only be published with a place among those that protect an
/// output: there must be no sound that no later POST would know of.
pub(super) fn protect(
    mut pair: Box<KirinSignalTrialOwner>,
    run: u64,
    diagnosis: &mut u8,
) -> Option<Box<KirinSignalTrialOwner>> {
    pair.protection = super::super::super::hold::Reservation::of(run);
    if pair.protection.is_none() {
        *diagnosis = NO_PLACE;
        return None;
    }
    Some(pair)
}

#[allow(clippy::too_many_arguments)] // Each part of the handed-off route is moved in exactly once.
pub(super) fn build_capture(
    spec: Prepared,
    admission: ApprovedProbeRoute,
    binding: ProbeRunBinding,
    stages: ProbeStages,
    table: Arc<ProbeTable>,
    phase: Phase,
    owner: Arc<MeasureResultOwner>,
    limit: i16,
    automatic: u8,
) -> Option<Box<KirinSignalTrialOwner>> {
    let p = &spec.pair;
    let (_, a) = p.pre.host.observed()?;
    let (_, z) = p.post.host.observed()?;
    let id = Id::new(p.take)?;
    let rate = a.format.rate_hz;
    if table.rate_hz() != rate
        || binding.trial().route.plan != p.plan
        || super::measure_pair_storage_project(p).is_none()
    {
        return None;
    }
    let frames = u64::try_from(table.samples().len()).ok()?;
    let (ingress, reader, _) = post_capture::prepare(PostCaptureSpec {
        binding,
        capture_id: id,
        channels: usize::from(a.format.channels),
        expected_frames: frames.checked_add(u64::from(rate) * 2)?,
        rate,
        callback_watermark_ns: Arc::new(AtomicU64::new(0)),
        owner_live: Arc::new(AtomicBool::new(true)),
        deadline: Instant::now() + Duration::from_secs(180),
    })?;
    let parts = SignalTrialParts::prepare(
        Arc::new(admission),
        binding,
        id,
        a,
        z,
        stages,
        Arc::clone(&table),
        ingress,
    )?;
    let mut pair = KirinSignalTrialOwner::from_prepared(parts);
    if matches!(&phase.schedule,Schedule::Body(s) if s.needs_floor()) {
        pair.control.pre_start.request_floor_before_publication();
        pair.control.post_control.request_floor_before_publication();
    }
    pair.control.post_control.await_product_delay();
    pair.control.post_control.expect_noise(phase.noise);
    // POST stays muted between two pilots of one press. Where the user is asked
    // to look at the master, its normal output returns first.
    if matches!(&phase.schedule, Schedule::Body(_))
        || phase.carry.reaches_past(binding.trial().ordinal, limit)
    {
        pair.control.post_control.expect_successor();
    }
    pair.product = Some(ProductCapture {
        reader,
        capture: None,
        _owner: owner,
        table,
        binding,
        delivered: false,
        spec,
        limit,
        automatic,
        observed_delay: None,
        drained: None,
        missing: 0,
        phase,
    });
    Some(pair)
}

include!("measure_product_handoff_continuation.rs");
