//! Only a completed route may hand off to the immutable body schedule.
//! Successors retain the same ownership ticket and original user action.
//! No fresh UI press is manufactured here.
use super::{
    body::{FixedProgram, Series},
    post_capture, Arc, AtomicBool, AtomicU64, Duration, Instant, KirinSignalTrialOwner,
    MeasureResultOwner, NonZeroU64 as Id, PostCaptureSpec, Prepared, ProbeRunBinding, ProbeStages,
    ProbeTable, ProductCapture, SignalTrialParts, StageState,
};
use crate::measure_display_ffi::recipes::ObservedMetrics;
use kirin_measure::{
    measure_probe_gate::qualification::{approved_probe_pair, ApprovedProbeRoute},
    measure_probe_write::WrittenProbeSpan,
};

#[path = "measure_product_file.rs"]
mod file;
use kirin_measure::measure_auto_inventory::session::bundle::file::{Part, Receipt};

// Boxing would allocate at each stage handoff; the schedule is moved by mem::replace, not copied.
#[allow(clippy::large_enum_variant)]
pub(super) enum Schedule {
    Safety(Option<FixedProgram>),
    Body(Series),
    Finished(ObservedMetrics),
    Revoked,
}

// One exact peak per measured channel, not a rounded interpolated lag.
// The first low-level proof is immutable through all subsequent captures.
#[derive(Default, Clone, Copy)]
pub(super) struct MarkerOrigin {
    bins: Option<[Option<usize>; 2]>,
    pub(super) changed: bool,
}
impl MarkerOrigin {
    pub(super) fn check(&mut self, first: bool, peaks: [Option<usize>; 2]) -> bool {
        if self.changed || peaks[0].is_none() {
            self.changed = true;
            return false;
        }
        match self.bins {
            None if first => self.bins = Some(peaks),
            Some(expected) if !first && peaks == expected => (),
            _ => self.changed = true,
        }
        !self.changed
    }
}

pub(super) struct Phase {
    pub(super) origin: MarkerOrigin,
    pub(super) schedule: Schedule,
    // This owner has already reclaimed both ports. Waiting has no Body,
    // no program permit and no ability to rearm the returned pilot.
    pub(super) pending_body: Option<(ProbeStages, super::WitnessObservation, Instant)>,
    pub(super) first_body_deadline: Option<Instant>,
    pub(super) press: Option<Id>,
    pub(super) armed: bool,
    pub(super) repeat_until: Option<Instant>,
    pub(super) span: Option<WrittenProbeSpan>,
    pub(super) journey: Option<Box<super::auto::Journey>>,
    file_part: Option<Box<(Part, Receipt)>>,
    pub(super) report: Option<super::program::ResultPoint>,
}
impl Phase {
    pub(super) fn new(schedule: Schedule) -> Self {
        Self {
            schedule,
            origin: MarkerOrigin::default(),
            pending_body: None,
            first_body_deadline: None,
            press: None,
            armed: false,
            repeat_until: None,
            span: None,
            journey: None,
            file_part: None,
            report: None,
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
        if self
            .phase
            .repeat_until
            .is_some_and(|deadline| Instant::now() >= deadline)
        {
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
                if let Some(deadline) = self.phase.first_body_deadline {
                    if now >= deadline {
                        control.stop();
                        return;
                    }
                    expires = expires.min(deadline);
                }
                active.press()
            }
            Schedule::Safety(_) if self.phase.repeat_until.is_some() => {
                let deadline = self.phase.repeat_until.unwrap();
                if now >= deadline {
                    control.stop();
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
            control.stop();
            return;
        };
        if !control.ready_to_press() {
            return;
        }
        // Different fresh PRE command, same bounded action. No route or
        // transport invalidation may carry authorization beyond this pair.
        if self.phase.press != Some(seq) || !control.arm_from_permit(seq, expires) {
            control.stop();
            return;
        }
        self.phase.armed = true;
    }

    pub(super) fn continuation(&self) -> u64 {
        if matches!(self.phase.schedule, Schedule::Body(_)) || self.phase.repeat_until.is_some() {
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
        fresh: Option<u64>,
    ) -> Option<Box<KirinSignalTrialOwner>> {
        // Preparing the first body table also consumes the confirmation
        // window. A slow preparation must not restart this timer.
        let confirmed_at = Instant::now();
        let prior = self.phase.press?;
        let press = match &self.phase.schedule {
            Schedule::Safety(_) => {
                stages.take_body_action(self.binding.trial(), prior.get(), review, fresh)?
            }
            Schedule::Body(_) if fresh.is_none() => prior,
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
        let admission = approved_probe_pair(route, pre, a, post, z)?;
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
                    fresh.is_some(),
                )?
            }
            Schedule::Body(mut series) => {
                series.consume(span, stages, self.capture.take()?, &self.table, &self.spec)?;
                if series.complete() {
                    let metrics = series.finish()?;
                    if let Some(action) = &mut journey {
                        let limited_floor = metrics.limited_floor;
                        let lags = metrics.receipts.iter().map(|t| t.lag_samples).collect();
                        let alignment = file::sweep_alignment(&metrics);
                        let mut report = action.accept(self, metrics)?;
                        let following = action.next()?;
                        action.progress(&mut report)?;
                        if limited_floor && matches!(report.kind, 23 | 25 | 32..=35) {
                            report.gaps |= 32;
                        }
                        self.phase.file_part = action
                            .accepted_rows()
                            .map(|part| file::packet(part, &report, lags, alignment));
                        self.phase.report = Some(report);
                        if let Some(program) = following {
                            series.advance(program, &admission)?;
                        } else {
                            self.phase.journey = journey;
                            return None;
                        }
                    } else {
                        self.phase.schedule = Schedule::Finished(metrics);
                        return None;
                    }
                }
                series
            }
            _ => return None,
        };
        let (stages, binding, table) = series.issue(*next, &admission)?;
        let mut phase = Phase::new(Schedule::Body(series));
        phase.origin = self.phase.origin;
        phase.press = Some(press);
        if fresh.is_some() {
            phase.first_body_deadline = Some(confirmed_at + Duration::from_secs(2));
        }
        phase.journey = journey;
        build_capture(
            *next,
            admission,
            binding,
            stages,
            table,
            phase,
            Arc::clone(&self._owner),
            self.limit,
            self.automatic,
        )
    }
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
        phase,
    });
    Some(pair)
}

/// # Safety
/// Only called with the sole control owner after publication preparation.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_product_continuation(
    owner: *const KirinSignalTrialOwner,
) -> u64 {
    std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        unsafe { owner.as_ref() }
            .and_then(|o| o.product.as_ref())
            .map_or(0, ProductCapture::continuation)
    }))
    .unwrap_or(0)
}
