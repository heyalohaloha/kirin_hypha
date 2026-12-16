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

#[path = "measure_product_controls.rs"]
pub(super) mod controls;
#[path = "measure_product_resolve.rs"]
mod resolver;

pub(super) struct Journey {
    session: AutoSession,
    file_cursor: session::bundle::file::Cursor,
    owner: MeasureTicket,
    first: Prepared,
    pending: Option<RecipeTicket>,
    ceiling: f64,
    baseline: f64,
    delay: Option<f64>,
    cursor: u32,
    missing: u32,
    gaps: u32,
    timing: resolver::PassiveTiming,
    noise: Option<(kirin_measure::measure_harmonics::HarmonicFloor, u32)>,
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
            project_hash: super::measure_pair_storage_project(&p.spec.pair)?.to_owned(),
            pre_instance_id: read(&p.spec.pair.pre.instance)?.to_owned(),
            post_instance_id: read(&p.spec.pair.post.instance)?.to_owned(),
            os: read(&h.os)?.to_owned(),
            daw_version: read(&h.version)?.to_owned(),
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
            file_cursor: Default::default(),
            pending: None,
            ceiling,
            baseline: p.observed_delay?,
            delay: None,
            cursor: 1,
            missing: 0,
            gaps: 0,
            timing: Default::default(),
            noise: None,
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
        if matches!(
            m.reading,
            Reading::Excess(None) | Reading::Quiet(_) | Reading::ToneGroup(None) | Reading::Column(None)
        ) {
            return self.accept_control(p, &ticket, &m);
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
        if matches!(m.reading, Reading::TimeStep(None) | Reading::AttackRelease(None)) {
            let attack = matches!(m.reading, Reading::AttackRelease(None));
            let burst = r.cell == Cell::Single(Family::Burst);
            let family = if attack {
                Family::AttackRelease
            } else if burst {
                Family::Burst
            } else {
                Family::Step
            };
            if r.cell != Cell::Single(family)
                || m.receipts.iter().any(|tr| {
                    tr.first.epoch != p.spec.preparation
                        || tr.first.clock_id != p.spec.pair.clock
                        || tr.digest != r.program_digest
                        || tr.body_frames != r.frames
                })
            {
                return None;
            }
            let out = ResultPoint {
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
                count: m.receipts.len() as u32,
                kind: if attack { 22 } else { 20 },
                qualifier: u32::from(burst),
                ..Default::default()
            };
            if !matches!(
                self.session.unavailable(
                    &ticket,
                    if attack {
                        "No resolved gain transition"
                    } else {
                        "No stable step or burst plateau"
                    }
                    .into()
                ),
                Advance::More | Advance::Complete
            ) {
                return None;
            }
            self.missing = self.missing.checked_add(1)?;
            return Some(out);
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
            if !matches!(&m.reading, Reading::StaticGap(..)) {
                let gain_db = trace.gain_db.filter(|x| x.is_finite())?;
                takes.push(GridGainTake {
                    receipt: trace.id,
                    gain_db,
                });
            } else if trace.digest != r.program_digest || !matches!(r.cell, Cell::Static(..)) {
                return None;
            }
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
            count: m.receipts.len() as u32,
            ..Default::default()
        };
        if let Reading::StaticGap(input, spread) = &m.reading {
            let reason = if spread.is_some() { "UNSETTLED" } else { "NO QUIET REFERENCE" };
            if !matches!(
                self.session.unavailable(&ticket, reason.into()),
                Advance::More | Advance::Complete
            ) {
                return None;
            }
            self.missing = self.missing.checked_add(1)?;
            out.kind = 18;
            out.measured_input = *input;
            if let Some([min, max]) = *spread {
                out.qualifier = 1;
                out.low = min;
                out.high = max;
            }
            return Some(out);
        }
        let mut db = takes.iter().map(|g| g.gain_db).collect::<Vec<_>>();
        db.sort_by(f64::total_cmp);
        out.low = *db.first()?;
        out.high = *db.last()?;
        out.value = db[db.len() / 2];
        match (&m.reading, r.cell) {
            (Reading::Excess(Some(_)), Cell::Single(Family::Smpte | Family::TwinTone | Family::Alias)) => {
                controls::excess(&mut out, &m.reading, Some(r.cell))?;
            }
            (Reading::Column(Some(rows)), Cell::Single(f)) => {
                let kind = match f {
                    Family::Left => 32,
                    Family::Right => 33,
                    Family::Mid => 34,
                    Family::Side => 35,
                    _ => return None,
                };
                super::spectral::column(&mut out, rows, kind)?;
            }
            (Reading::Sync { lag_samples }, Cell::Single(Family::Sync)) => {
                if !lag_samples.is_finite() || self.delay.is_some() {
                    return None;
                }
                self.delay = Some(*lag_samples);
                out.kind = 10;
                out.value = *lag_samples;
                out.low = *lag_samples;
                out.high = *lag_samples;
                for (row, take) in out.levels.iter_mut().zip(&m.receipts) {
                    row[0] = take.lag_samples;
                }
            }
            (
                Reading::ToneGroup(Some(tones)),
                Cell::Single(f @ (Family::Harmonics18 | Family::Harmonics6 | Family::Thdn)),
            ) => {
                controls::pack(
                    &mut out,
                    tones,
                    match f {
                        Family::Harmonics18 => 27,
                        Family::Harmonics6 => 28,
                        _ => 30,
                    },
                )?;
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
            (Reading::TimeStep(Some(x)), Cell::Single(Family::Step | Family::Burst)) => {
                out.time_step(
                    x.percent,
                    x.milliseconds,
                    x.waveform.as_deref(),
                    if r.cell == Cell::Single(Family::Burst) { 26 } else { 19 },
                )?;
            }
            (Reading::AttackRelease(Some(trials)), Cell::Single(Family::AttackRelease)) => {
                out.dynamic(&trials.crossings, trials.rms.as_deref(), 21)?
            }
            (Reading::Pink(rows), Cell::Single(Family::Pink)) => {
                if rows.ticket != self.owner || !rows.capture.iter().copied().eq(m.receipts.iter().map(|c| c.id)) {
                    return None;
                }
                out.pink(rows, 13)?;
                self.attach_timing(&mut out);
            }
            (Reading::Grid(g), Cell::Gain(..) | Cell::Static(..)) => {
                if (g.hz - r.actual_hz).abs() > 1e-6 {
                    return None;
                }
                if !g.measured_pre_peak_dbfs.is_finite() {
                    return None;
                }
                out.measured_input = g.measured_pre_peak_dbfs;
                if let Cell::Gain(..) = r.cell {
                    out.distortion(&g.thd, p.spec.pair.pre.host.rate)?;
                }
                out.kind = if matches!(r.cell, Cell::Gain(..)) { 11 } else { 12 };
                use kirin_measure::measure_offline::harmonics::Repeatability;
                match g.gain {
                    Repeatability::Measured { db, .. } => out.value = db,
                    Repeatability::Varying { min_db, max_db } => {
                        out.low = min_db;
                        out.high = max_db;
                        // Existing scalar carrier, reserved for gain state in AUTO kinds 11/12.
                        out.levels[2][4] = 1.;
                    }
                    _ => return None,
                }
            }
            (Reading::Levels { trials, true_peak }, Cell::Single(f))
                if *true_peak == matches!(f, Family::TruePeak | Family::TruePeakPair) =>
            {
                out.levels(trials, p.spec.pair.pre.host.rate, &m)?;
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
                    HistoryVerdict::Stable { .. } => {
                        let quiet = takes.get(..3)?;
                        out.low = quiet.iter().map(|t| t.gain_db).min_by(f64::total_cmp)?;
                        out.high = quiet.iter().map(|t| t.gain_db).max_by(f64::total_cmp)?;
                    }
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
            if out.kind == 15 && out.qualifier & 3 == 0 {
                let history = self.session.accepted_history(point)?;
                if history.state != kirin_measure::measure_presentation::MeasureState::Measured {
                    return None;
                }
                out.value = history.value?;
                if !(out.low..=out.high).contains(&out.value) { return None; }
            }
            let selection = self.session.select(point)?;
            if self.session.remeasure(&selection)?.program_digest != out.digest {
                return None;
            }
        }
        Some(out)
    }
    pub(super) fn accepted_rows(&mut self) -> Option<session::bundle::file::Part> {
        self.file_cursor.collect(&self.session)
    }
    pub(super) fn progress(&self, out: &mut ResultPoint) -> Option<()> {
        let (done, total) = self.session.counts();
        out.measured = done.try_into().ok()?;
        out.total = total.try_into().ok()?;
        out.missing = self.missing;
        out.gaps = self.gaps | self.timing_flags(out.ordinal) | u32::from(self.session.hardware_status().is_some());

        out.finished = u32::from(self.session.state() == Advance::Complete);
        Some(())
    }
}
