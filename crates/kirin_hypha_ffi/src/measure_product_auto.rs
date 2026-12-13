//! One non-RT AUTO ledger per user action. This never authorizes a probe:
//! the exact same route, observation, clock and bounded permit checks still
//! apply at each transition through the native safety and emission controls.
use super::{
    body::FixedProgram, program::ResultPoint, read, Arc, NonZeroU64 as Id, Prepared, ProbeRenderClock, ProductCapture,
};
use crate::measure_display_ffi::recipes::{ControlEvidence, MetricPlan, ObservedMetrics, PlannedTake, Reading, Treatment};
use kirin_measure::{
    measure_auto_grid::GridGainTake,
    measure_auto_inventory::session::{self, Advance, AutoSession, Cell, Family, RecipeTicket, RunContext},
    measure_export::Wrapper,
    measure_offline::level_frequency::GridKey,
    measure_probe_signal::program::{resolve_cell, ResolvedCell},
    measure_result_owner::MeasureTicket,
};

pub(super) struct Journey {
    session: AutoSession,
    owner: MeasureTicket,
    first: Prepared,
    pending: Option<RecipeTicket>,
    ceiling: f64,
    baseline: f64,
    delay: Option<f64>,
    cursor: u32,
    missing: u32,
}
fn evidence(
    t: &RecipeTicket,
    id: Id,
    digest: [u8; 32],
    start: ProbeRenderClock,
    first: i64,
    frames: Id,
) -> Option<session::CaptureProof> {
    Some(session::CaptureProof {
        point: t.point,
        plan: t.recipe.plan,
        digest,
        receipt: id,
        first,
        clock: Id::new(start.clock_id)?,
        epoch: Id::new(start.epoch)?,
        frames,
    })
}
impl Journey {
    /// Called only after a real, witnessed, correctly received first safety mark.
    pub(super) fn begin(p: &ProductCapture, gain: f32) -> Option<Box<Self>> {
        let h = &p.spec.pair.pre.host;
        let owner = p.binding.ticket();
        let id = Id::new(p.spec.pair.run)?;
        let trial = p.binding.trial();
        if p.automatic != 1 || trial.ordinal != 1 || trial.peak_cdbfs != -6000 || !gain.is_finite() || gain >= 20. {
            return None;
        }
        let mut session = session::begin_auto(RunContext {
            ticket: owner,
            run: id,
            pair_epoch: Id::new(p.spec.pair.generation)?,
            host: read(&h.executable)?.to_owned(),
            hypha_version: read(&p.spec.pair.pre.build)?.rsplit_once(':')?.1.to_owned(),
            wrapper: match h.wrapper {
                1 => Wrapper::Au,
                2 => Wrapper::Vst3,
                3 => Wrapper::Aax,
                _ => return None,
            },
            sample_rate: h.rate,
            buffer_frames: h.buffer,
            calibration: None,
            delay_samples: p.observed_delay?,
        })?;
        let ceiling = f64::from(p.limit) / 100.;
        let cell = session.next_cell()?;
        let res = resolve_cell(cell, h.rate, Id::new(p.spec.pair.plan)?, id.get(), ceiling).ok()?;
        let (start, end) = p.phase.span.as_ref()?.range();
        if cell != Cell::Single(Family::Safety)
            || res.recipe.program_digest != p.table.program_digest()
            || (end.checked_sub(start.position)? as u64) != res.recipe.frames.get()
            || start.clock_id != p.spec.pair.clock
            || start.epoch != p.spec.preparation
        {
            return None;
        }
        let ticket = session.next_recipe(res.recipe)?;
        let receipt = Id::new(p.spec.pair.take)?;
        let proof = evidence(
            &ticket,
            receipt,
            p.table.program_digest(),
            start,
            start.position,
            ticket.recipe.frames,
        )?;
        if session.accept(session::ObservedMetrics {
            ticket,
            owner,
            qualified: true,
            takes: vec![GridGainTake {
                receipt,
                gain_db: f64::from(gain),
            }],
            evidence: vec![proof],
        }) != Advance::More
        {
            return None;
        }
        Some(Box::new(Self {
            session,
            owner,
            first: p.spec,
            pending: None,
            ceiling,
            baseline: p.observed_delay?,
            delay: None,
            cursor: 1,
            missing: 0,
        }))
    }

    pub(super) fn matches(&self, p: &ProductCapture) -> bool {
        let mut fixed = self.first;
        fixed.pair.run = p.spec.pair.run;
        fixed.pair.take = p.spec.pair.take;
        fixed == p.spec
            && p.observed_delay
                .is_some_and(|d| (self.delay.unwrap_or(self.baseline) - d).abs() < 1.0)
            && self.owner == p.binding.ticket()
            && p.automatic == 1
            && self.ceiling == f64::from(p.limit) / 100.
    }

    fn resolve(&self, cell: Cell) -> Result<(FixedProgram, session::ResolvedRecipe), &'static str> {
        let rate = self.first.pair.pre.host.rate;
        let plan = Id::new(self.first.pair.plan).ok_or("Unknown plan")?;
        let seed = self.first.pair.run;
        Self::compile(&self.first, self.ceiling, seed, plan, rate, cell, self.delay.is_some())
    }
    pub(super) fn compile(
        spec: &Prepared,
        ceiling: f64,
        seed: u64,
        plan: Id,
        rate: u32,
        cell: Cell,
        aligned: bool,
    ) -> Result<(FixedProgram, session::ResolvedRecipe), &'static str> {
        use Cell::*;
        use Family::*;
        // No channel controls, bypass runs, independent noise floors or
        // calibration may be inferred from the ordinal or a UI preset.
        let kind = match cell {
            Single(Sync) => MetricPlan::Sync,
            Single(Loudness) if spec.pair.pre.host.channels != 2 => {
                return Err("Requires the calibrated stereo level probe")
            }
            Single(Pink) => MetricPlan::Pink,
            Single(Loudness) => MetricPlan::Level,
            Single(TruePeak | TruePeakPair) => MetricPlan::Peak,
            Gain(..) | Static(..) | HistoryStatic(..) | HistoryGain(..) => MetricPlan::Level,
            Single(Sweep) => MetricPlan::Sweep,
            Single(HarmonicSweep) => MetricPlan::LogOrders,
            Single(NoiseFloor) => return Err("Independent source and return noise floors unavailable"),
            Single(Cpu) => return Err("No qualified callback timing"),
            Single(Hardware) => return Err("No active calibration"),
            _ => return Err("Independent control or metric recipe unavailable"),
        };
        if !aligned && !matches!(kind, MetricPlan::Sync) {
            return Err("No measured clock alignment");
        }
        let raw = resolve_cell(cell, rate, plan, seed, ceiling).map_err(|_| "Rate, level or source unavailable")?;
        let ResolvedCell { recipe, program, pink } = if cell == Single(Sync) {
            raw
        } else {
            raw.with_sync(rate, ceiling).map_err(|_| "Could not synchronize stimulus")?
        };
        let metric = if let Gain(..) | Static(..) = cell {
            if recipe.frames.get() != u64::from(rate) || recipe.actual_hz.fract() != 0. || recipe.actual_hz < 1. {
                return Err("Not a coherent level point");
            }
            MetricPlan::Grid(GridKey {
                bin: recipe.actual_hz as usize,
                input_mdbfs: i32::from(recipe.level_cdbfs) * 10,
            })
        } else if matches!(cell, HistoryStatic(..) | HistoryGain(..)) {
            if recipe.frames.get() != 3 * u64::from(rate) || recipe.actual_hz.fract() != 0. || recipe.actual_hz < 1. {
                return Err("Not a coherent history point");
            }
            MetricPlan::History {
                bin: recipe.actual_hz as usize,
            }
        } else {
            kind
        };
        let main = Arc::new(program.into_table());
        let pink = pink.map(|q| Arc::new(q.into_table()));
        let mut tables = vec![];
        let mut schedule = vec![];
        for i in 0..cell.repeats() {
            let (table, treatment) = match &pink {
                Some(alt) if i >= 3 => (alt, Treatment::LoudHistory),
                Some(_) => (&main, Treatment::QuietHistory),
                None => (&main, Treatment::Main),
            };
            let n = table.samples().len();
            let offset = if cell == Single(Sync) { 0 } else { table.sync_frames() };
            if n.checked_sub(offset).map(|f| f as u64) != Some(recipe.frames.get()) {
                return Err("Inconsistent program coverage");
            }
            schedule.push(PlannedTake {
                channel: 0,
                digest: table.program_digest(),
                interval: offset..n,
                treatment,
            });
            tables.push(Arc::clone(table));
        }
        let q = FixedProgram {
            id: plan,
            tables,
            schedule,
            metric,
            controls: ControlEvidence::default(),
        };
        q.validate(spec).ok_or("No bounded capture for format")?;
        Ok((q, recipe))
    }
    pub(super) fn next(&mut self) -> Option<Option<FixedProgram>> {
        if self.pending.is_some() {
            return None;
        }
        loop {
            if self.session.state() == Advance::Complete {
                return Some(None);
            }
            let cell = self.session.next_cell()?;
            self.cursor = self.cursor.checked_add(1)?;
            // Hard upper bound for one finite action. Refinement is generated
            // exactly once by AutoSession, not by receipt callbacks.
            if self.cursor > 16384 {
                return None;
            }
            match self.resolve(cell) {
                Ok((q, r)) => {
                    let t = self.session.next_recipe(r)?;
                    if t.point.run.get() != self.first.pair.run || t.point.ordinal != self.cursor {
                        return None;
                    }
                    self.pending = Some(t);
                    return Some(Some(q));
                }
                Err(reason) => {
                    self.missing = self.missing.checked_add(1)?;
                    if !matches!(
                        self.session.unavailable_before_prepare(cell, reason.into()),
                        Advance::More | Advance::Complete
                    ) {
                        return None;
                    }
                }
            }
        }
    }
    pub(super) fn accept(&mut self, p: &ProductCapture, m: ObservedMetrics) -> Option<ResultPoint> {
        if !self.matches(p) || self.owner != m.ticket || p.binding.trial().route != m.route {
            return None;
        }
        let ticket = self.pending.take()?;
        let r = &ticket.recipe;
        if m.recipe_id != r.plan
            || r.plan.get() != p.spec.pair.plan
            || m.receipts.len() != r.cell.repeats()
            || m.receipts.last()?.id.get() != p.spec.pair.take
        {
            return None;
        }
        if matches!(&m.reading, Reading::UnqualifiedSweep) {
            if !matches!(r.cell, Cell::Single(Family::Sweep | Family::HarmonicSweep)) || m.receipts.len() != 3 {
                return None;
            }
            let mut missing = ResultPoint {
                digest: r.program_digest,
                run: p.spec.pair.run,
                plan: p.spec.pair.plan,
                receipt: p.spec.pair.take,
                generation: p.spec.pair.generation,
                session: ticket.point.run.get(),
                ordinal: ticket.point.ordinal,
                seed: r.seed,
                frames: r.frames.get(),
                hz: r.actual_hz,
                peak: f64::from(r.level_cdbfs) / 100.,
                count: 3,
                kind: 24,
                qualifier: u32::from(r.cell == Cell::Single(Family::HarmonicSweep)),
                ..Default::default()
            };
            if !matches!(
                self.session.unavailable(&ticket, "No independent sweep floor".into()),
                Advance::More | Advance::Complete
            ) {
                return None;
            }
            self.missing = self.missing.checked_add(1)?;
            missing.missing = self.missing;
            return Some(missing);
        }
        let mut proof = vec![];
        let mut takes = vec![];
        for trace in &m.receipts {
            if trace.first.epoch != p.spec.preparation
                || trace.first.clock_id != p.spec.pair.clock
                || trace.body_frames != r.frames
                || trace.body_first < trace.first.position
                || self.delay.is_some_and(|d| (trace.lag_samples - d).abs() > 0.5)
            {
                return None;
            }
            let gain_db = trace.gain_db.filter(|x| x.is_finite())?;
            takes.push(GridGainTake {
                receipt: trace.id,
                gain_db,
            });
            proof.push(evidence(
                &ticket,
                trace.id,
                trace.digest,
                trace.first,
                trace.body_first,
                trace.body_frames,
            )?);
        }
        let mut out = ResultPoint {
            digest: r.program_digest,
            run: p.spec.pair.run,
            plan: p.spec.pair.plan,
            receipt: p.spec.pair.take,
            generation: p.spec.pair.generation,
            session: ticket.point.run.get(),
            ordinal: ticket.point.ordinal,
            seed: r.seed,
            frames: r.frames.get(),
            hz: r.actual_hz,
            peak: f64::from(r.level_cdbfs) / 100.,
            count: takes.len() as u32,
            ..Default::default()
        };
        let mut db = takes.iter().map(|g| g.gain_db).collect::<Vec<_>>();
        db.sort_by(f64::total_cmp);
        out.low = *db.first()?;
        out.high = *db.last()?;
        out.value = db[db.len() / 2];
        match (&m.reading, r.cell) {
            (Reading::Sync { lag_samples }, Cell::Single(Family::Sync)) => {
                if !lag_samples.is_finite() || self.delay.is_some() {
                    return None;
                }
                self.delay = Some(*lag_samples);
                out.kind = 10;
                out.value = *lag_samples;
                out.low = *lag_samples;
                out.high = *lag_samples;
            }
            (Reading::Orders(rows), Cell::Single(Family::HarmonicSweep)) => super::spectral::harmonics(&mut out, rows, 25)?,
            (
                Reading::Sweep {
                    observations,
                    gain,
                    trace,
                    lag,
                },
                Cell::Single(Family::Sweep),
            ) => {
                out.sweep(observations, gain, 23)?;
                super::spectral::sweep(&mut out, observations, gain, trace, *lag)?;
            }
            (Reading::Pink(rows), Cell::Single(Family::Pink)) => {
                if rows.ticket != self.owner || !rows.capture.iter().copied().eq(m.receipts.iter().map(|c| c.id)) {
                    return None;
                }
                out.pink(rows, 13)?;
            }
            (Reading::Grid(g), Cell::Gain(..) | Cell::Static(..)) => {
                if (g.hz - r.actual_hz).abs() > 1e-6 {
                    return None;
                }
                if !g.measured_pre_peak_dbfs.is_finite() {
                    return None;
                }
                out.measured_input = g.measured_pre_peak_dbfs;
                out.kind = if matches!(r.cell, Cell::Gain(..)) { 11 } else { 12 };
            }
            (Reading::Levels { trials, true_peak }, Cell::Single(f))
                if *true_peak == matches!(f, Family::TruePeak | Family::TruePeakPair) =>
            {
                let mut gains = [0.; 3];
                for (i, (a, b)) in trials.iter().enumerate() {
                    let (pre, post) = if matches!(f, Family::TruePeak | Family::TruePeakPair) {
                        (a.capture_true_peak_dbtp?, b.capture_true_peak_dbtp?)
                    } else {
                        (a.final_lufs_m?, b.final_lufs_m?)
                    };
                    gains[i] = post - pre;
                }
                if gains.iter().any(|x| !x.is_finite()) {
                    return None;
                }
                gains.sort_by(f64::total_cmp);
                [out.low, out.value, out.high] = gains;
                out.kind = match f {
                    Family::TruePeak => 14,
                    Family::Loudness => 16,
                    Family::TruePeakPair => 17,
                    _ => return None,
                };
            }
            (Reading::History(verdict), Cell::HistoryGain(..) | Cell::HistoryStatic(..)) => {
                use kirin_measure::measure_offline::history::HistoryVerdict;
                out.kind = 15;
                out.qualifier = if matches!(r.cell, Cell::HistoryStatic(..)) { 4 } else { 0 };
                match verdict {
                    HistoryVerdict::Unknown => return None,
                    HistoryVerdict::Stable { .. } => {}
                    HistoryVerdict::History { loud_minus_quiet_db, .. } => {
                        if !loud_minus_quiet_db.is_finite() {
                            return None;
                        }
                        out.qualifier |= 1;
                        out.value = *loud_minus_quiet_db;
                    }
                    HistoryVerdict::Varying { .. } => out.qualifier |= 2,
                }
            }
            _ => return None,
        }
        if !matches!(
            self.session.accept(session::ObservedMetrics {
                owner: self.owner,
                ticket,
                qualified: true,
                evidence: proof,
                takes
            }),
            Advance::More | Advance::Complete
        ) {
            return None;
        }
        if out.kind != 10 {
            let point = session::PointId {
                run: Id::new(out.session)?,
                ordinal: out.ordinal,
            };
            let selection = self.session.select(point)?;
            if self.session.remeasure(&selection)?.program_digest != out.digest {
                return None;
            }
        }
        Some(out)
    }
    pub(super) fn progress(&self, out: &mut ResultPoint) -> Option<()> {
        let (done, total) = self.session.counts();
        out.measured = done.try_into().ok()?;
        out.total = total.try_into().ok()?;
        out.missing = self.missing;
        out.finished = u32::from(self.session.state() == Advance::Complete);
        Some(())
    }
}
