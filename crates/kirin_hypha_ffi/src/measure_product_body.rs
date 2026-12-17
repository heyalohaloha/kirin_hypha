//! Off-RT finite continuation. Built before the first press; after a complete
//! safety trial each piece consumes exactly one ticket and both receipts.
use super::{Arc, NonZeroU64 as Id, Prepared, ProbeRunBinding, ProbeStages, ProbeTable};
use crate::measure_display_ffi::{
    post_capture::FinishedPostCapture,
    recipes::{
        self, AnalysisRecipe, ControlEvidence, MetricPlan, NativeReceipt, ObservedMetrics,
        PlannedTake, VerifiedTake,
    },
};
use kirin_measure::measure_probe_response::{QuietFloor, SweepNoiseFloor};
use kirin_measure::{
    measure_probe_gate::{
        qualification::ApprovedProbeRoute, ProbeRenderClock, ProbeRepeatMark, ProbeRepeatSeries,
    },
    measure_probe_write::WrittenProbeSpan,
    measure_run_types::{ArmedRun, PairKey, PointId, PreparedRun, RecipeTicket, RunPermit},
};
use std::time::{Duration, Instant};

pub(super) struct FixedProgram {
    pub(super) id: Id,
    pub(super) tables: Vec<Arc<ProbeTable>>,
    pub(super) schedule: Vec<PlannedTake>,
    pub(super) metric: MetricPlan<'static>,
    pub(super) controls: ControlEvidence<'static>,
}

impl FixedProgram {
    pub(super) fn validate(&self, p: &Prepared) -> Option<()> {
        let host = &p.pair.pre.host;
        if self.tables.is_empty()
            || self.tables.len() != self.schedule.len()
            || self.schedule.len() > 32
        {
            return None;
        }
        for (table, spec) in self.tables.iter().zip(&self.schedule) {
            if table.program_digest() != spec.digest
                || table.rate_hz() != host.rate
                || spec.interval.is_empty()
                || spec.interval.end > table.samples().len()
                || spec.channel >= usize::from(host.channels)
                || table
                    .right_samples()
                    .is_some_and(|r| host.channels != 2 || r.len() != table.samples().len())
                || if matches!(self.metric, MetricPlan::Sync) {
                    table.sync_frames() != 4096
                        || table.samples().len() != 4096
                        || spec.interval != (0..4096)
                } else {
                    spec.interval.start < table.sync_frames()
                }
                || !(32..=4096).contains(&table.sync_frames())
                || table.samples().len() + host.rate as usize * 2
                    > kirin_measure::measure_probe_signal::max_capture_frames(host.rate)? as usize
            {
                return None;
            }
        }
        Some(())
    }

    fn recipe(&self, safety: ProbeRunBinding) -> AnalysisRecipe<'_> {
        AnalysisRecipe {
            recipe_id: self.id,
            safety,
            sample_rate_hz: self.tables[0].rate_hz(),
            schedule: &self.schedule,
            metric: self.metric,
        }
    }
}

fn admitted(p: &Prepared, confirmed_once: bool) -> Option<PairKey> {
    let a = p.pair.pre;
    let b = p.pair.post;
    let (a_host, pre) = a.host.observed()?;
    let (b_host, post) = b.host.observed()?;
    if !a_host.matches(b_host)
        || a.post != 0
        || b.post != 1
        || a.project != b.project
        || a.build != b.build
        || a.process != b.process
        || a.topology != b.topology
        || a.route != b.route
        // The exceptional case has both original zeroes, never a mapped
        // or inferred topology. The fresh press belongs to this series only.
        || !((a.route == 1 && a.topology != 0)
            || (confirmed_once && a.topology == 0 && matches!(a.route, 0 | 1)))
        || a.host.device_identity == 0
        || a.host.device_identity != b.host.device_identity
        || pre.format != post.format
    {
        return None;
    }
    Some(PairKey {
        build: super::read(&a.build)?.to_owned(),
        process: a.process,
        project: super::read(&a.project)?.to_owned(),
        pre_id: super::read(&a.instance)?.to_owned(),
        post_id: super::read(&b.instance)?.to_owned(),
        pair: Id::new(p.pair.generation)?,
        pre,
        post,
        clock: Id::new(p.pair.clock)?,
        clock_epoch: Id::new(p.preparation)?,
        clock_source: a.host.clock_source,
    })
}

pub(super) struct Series {
    program: FixedProgram,
    safety: ProbeRunBinding,
    stages: ProbeStages,
    prior: (ProbeRenderClock, i64),
    repeat: ProbeRepeatSeries,
    issued: Option<ProbeRepeatMark>,
    takes: Vec<VerifiedTake>,
    floors: [Option<[QuietFloor; 2]>; 3],
    seen: usize,
    permit: RunPermit,
    armed: ArmedRun,
    press: Id,
    deadline: Instant,
    last: Prepared,
    confirmed_once: bool,
}

impl Series {
    #[allow(clippy::too_many_arguments)] // Separate proofs of one press, checked together.
    pub(super) fn begin(
        program: FixedProgram,
        p: Prepared,
        admitted_route: &ApprovedProbeRoute,
        safety: ProbeRunBinding,
        stages: ProbeStages,
        safety_span: WrittenProbeSpan,
        press: Id,
        confirmed_once: bool,
    ) -> Option<Self> {
        program.validate(&p)?;
        if safety_span.trial() != safety.trial()
            || stages.completed_trial() != Some(safety.trial())
            || safety.trial().route.plan != p.pair.plan
        {
            return None;
        }
        let repeat = ProbeRepeatSeries::after_safety(safety, &stages, admitted_route)?;
        let armed = ArmedRun {
            prepared: PreparedRun {
                pair: admitted(&p, confirmed_once)?,
                plan: Id::new(p.pair.plan)?,
                run: Id::new(p.pair.run)?,
                take: Id::new(p.pair.take)?,
            },
            publication: Id::new(p.preparation)?,
        };
        let permit = Self::bound(&program, &armed, press)?;
        Some(Self {
            prior: safety_span.range(),
            issued: None,
            permit,
            press,
            armed,
            repeat,
            program,
            safety,
            stages,
            takes: vec![],
            floors: [None; 3],
            seen: 0,
            deadline: Instant::now() + Duration::from_secs(180),
            last: p,
            confirmed_once,
        })
    }

    fn bound(program: &FixedProgram, armed: &ArmedRun, press: Id) -> Option<RunPermit> {
        let tickets = program
            .schedule
            .iter()
            .enumerate()
            .map(|(i, t)| {
                Some(RecipeTicket {
                    origin: PointId {
                        run: armed.prepared.run,
                        ordinal: Id::new(i as u64 + 1)?,
                    },
                    plan: armed.prepared.plan,
                    program_digest: t.digest,
                    repeats: 1,
                })
            })
            .collect::<Option<Box<[_]>>>()?;
        RunPermit::bounded(armed.clone(), press, tickets)
    }

    // Only the next immutable program of the same bounded AUTO session.
    // Do not rebind the pair, press, clock, initial safety, or prior end.
    pub(super) fn advance(
        &mut self,
        program: FixedProgram,
        route: &ApprovedProbeRoute,
    ) -> Option<()> {
        if self.issued.is_some()
            || !self.takes.is_empty()
            || Instant::now() >= self.deadline
            || admitted(&self.last, self.confirmed_once)? != self.armed.prepared.pair
            || program.id != self.armed.prepared.plan
        {
            return None;
        }
        program.validate(&self.last)?;
        self.repeat = ProbeRepeatSeries::after_safety(self.safety, &self.stages, route)?;
        self.permit = Self::bound(&program, &self.armed, self.press)?;
        self.program = program;
        self.floors = [None; 3];
        self.seen = 0;
        self.deadline = Instant::now() + Duration::from_secs(180);
        Some(())
    }
    pub(super) fn issue(
        &mut self,
        next: Prepared,
        route: &ApprovedProbeRoute,
    ) -> Option<(ProbeStages, ProbeRunBinding, Arc<ProbeTable>)> {
        let steps = self.takes.len();
        if self.issued.is_some()
            || Instant::now() >= self.deadline
            || next.pair.run <= self.last.pair.run
            || next.pair.take <= self.last.pair.take
            || self.takes.iter().any(|t| !t.live())
        {
            return None;
        }
        let mut expected = self.last;
        expected.pair.run = next.pair.run;
        expected.pair.take = next.pair.take;
        if next != expected || admitted(&next, self.confirmed_once)? != self.armed.prepared.pair {
            return None;
        }
        let ticket = self.permit.advance(&self.armed, self.press)?;
        let table = self.program.tables.get(steps)?;
        if ticket.origin.ordinal.get() != steps as u64 + 1
            || ticket.program_digest != table.program_digest()
            || ticket.plan.get() != next.pair.plan
            || ticket.repeats != 1
        {
            return None;
        }
        if steps != 0 && steps.is_multiple_of(3) {
            self.repeat.retire();
            self.repeat = ProbeRepeatSeries::after_safety(self.safety, &self.stages, route)?;
        }
        let (trial, mark) = self.repeat.prepare_next(Id::new(next.pair.take)?)?;
        self.issued = Some(mark);
        self.last = next;
        Some((trial, mark.for_run(self.safety)?, Arc::clone(table)))
    }

    pub(super) fn needs_floor(&self) -> bool {
        matches!(
            self.program.metric,
            MetricPlan::Sweep | MetricPlan::LogOrders | MetricPlan::Column(_)
        )
    }
    pub(super) fn set_floor(&mut self, floor: Option<[QuietFloor; 2]>) {
        // This series owns the same ticket, route and clock throughout.
        // A later observation must never heal a missing or duplicated take.
        self.program.controls.floor = None;
        if !self.needs_floor()
            || self.issued.is_none()
            || self.seen != self.takes.len()
            || self.seen >= 3
        {
            self.seen = usize::MAX;
            return;
        }
        self.floors[self.seen] = floor;
        self.seen += 1;
        if let [Some(a), Some(b), Some(c)] = self.floors {
            self.program.controls.floor = SweepNoiseFloor::from_quiet([a, b, c]);
        }
    }
    pub(super) fn consume(
        &mut self,
        span: WrittenProbeSpan,
        stages: ProbeStages,
        capture: FinishedPostCapture,
        table: &ProbeTable,
        spec: &Prepared,
    ) -> Option<()> {
        let mark = self.issued.take()?;
        if &self.last != spec || Instant::now() >= self.deadline {
            return None;
        }
        let (start, end) = span.range();
        let (prev, prior_end) = self.prior;
        if start.epoch != prev.epoch
            || start.clock_id != prev.clock_id
            || start.source != prev.source
            || start.position < prior_end
            || start.clock_id != spec.pair.clock
            || start.epoch != spec.preparation
            || mark.capture_id().get() != spec.pair.take
        {
            return None;
        }
        let accepted = self.repeat.accept_repeat(mark, &stages, &span)?;
        let offset =
            usize::try_from(start.position.checked_sub(capture.host_span()?.start)?).ok()?;
        let max_delay = capture
            .samples()?
            .len()
            .checked_div(capture.channels())?
            .checked_sub(offset.checked_add(table.samples().len())?)?;
        let t = VerifiedTake::seal(
            &self.program.recipe(self.safety),
            self.takes.len(),
            &self.stages,
            mark,
            NativeReceipt { span, accepted },
            capture,
            table,
            max_delay,
        )?;
        self.takes.push(t);
        self.prior = (start, end);
        Some(())
    }

    pub(super) fn press(&self) -> Option<Id> {
        (self.issued.is_some() && Instant::now() < self.deadline).then_some(self.press)
    }
    pub(super) fn complete(&self) -> bool {
        self.issued.is_none() && self.takes.len() == self.program.tables.len()
    }
    pub(super) fn finish(&mut self) -> Option<ObservedMetrics> {
        self.permit.revoke();
        self.repeat.retire();
        if !self.complete() || Instant::now() >= self.deadline {
            return None;
        }
        recipes::analyse_recipe(
            &self.program.recipe(self.safety),
            std::mem::take(&mut self.takes),
            &self.program.controls,
        )
        .ok()
    }
}
