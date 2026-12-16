//! One non-RT AUTO ledger per user action. This never authorizes a probe:
//! the exact same route, observation, clock and bounded permit checks still
//! apply at each transition through the native safety and emission controls.
use super::{
    body::FixedProgram, program::ResultPoint, read, Arc, NonZeroU64 as Id, Prepared,
    ProbeRenderClock, ProductCapture,
};
use crate::measure_display_ffi::recipes::{
    ControlEvidence, MetricPlan, ObservedMetrics, PlannedTake, Reading, Treatment,
};
use kirin_measure::{
    measure_auto_grid::GridGainTake,
    measure_auto_inventory::session::{
        self, Advance, AutoSession, Cell, Family, RecipeTicket, RunContext,
    },
    measure_export::Wrapper,
    measure_offline::level_frequency::GridKey,
    measure_probe_signal::program::{resolve_cell, ResolvedCell},
    measure_result_owner::MeasureTicket,
};
#[path = "measure_product_auto_begin.rs"]
mod begin;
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
            Reading::Excess(None)
                | Reading::Quiet(_)
                | Reading::ToneGroup(None)
                | Reading::Column(None)
        ) {
            return self.accept_control(p, &ticket, &m);
        }
        if matches!(&m.reading, Reading::UnqualifiedSweep) {
            if !matches!(r.cell, Cell::Single(Family::Sweep | Family::HarmonicSweep))
                || m.receipts.len() != 3
            {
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
                self.session
                    .unavailable(&ticket, "No independent sweep floor".into()),
                Advance::More | Advance::Complete
            ) {
                return None;
            }
            self.missing = self.missing.checked_add(1)?;
            missing.missing = self.missing;
            return Some(missing);
        }
        if matches!(
            m.reading,
            Reading::TimeStep(None) | Reading::AttackRelease(None)
        ) {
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
        use kirin_measure::measure_offline::harmonics::Repeatability;
        let missing_gain = if let Reading::Grid(g) = &m.reading {
            match g.gain {
                Repeatability::NotMeasured => 2.,
                Repeatability::BelowFloor => 3.,
                Repeatability::OutOfRange => 4.,
                _ => 0.,
            }
        } else {
            0.
        };
        let mut proof = vec![];
        let mut takes = vec![];
        for trace in &m.receipts {
            if trace.first.epoch != p.spec.preparation
                || trace.first.clock_id != p.spec.pair.clock
                || trace.body_frames != r.frames
                || trace.body_first < trace.first.position
                || self
                    .delay
                    .is_some_and(|d| (trace.lag_samples - d).abs() > 0.5)
            {
                return None;
            }
            if !matches!(&m.reading, Reading::StaticGap(..)) {
                if let Some(gain_db) = trace.gain_db.filter(|x| x.is_finite()) {
                    takes.push(GridGainTake {
                        receipt: trace.id,
                        gain_db,
                    });
                } else if missing_gain == 0. {
                    return None;
                }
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
            let reason = if spread.is_some() {
                "UNSETTLED"
            } else {
                "NO QUIET REFERENCE"
            };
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
        if missing_gain != 0. && takes.len() != m.receipts.len() {
            let Reading::Grid(g) = &m.reading else {
                return None;
            };
            out.kind = if matches!(r.cell, Cell::Gain(..)) {
                11
            } else {
                12
            };
            out.measured_input = g.measured_pre_peak_dbfs;
            out.levels[2][3] = 1.;
            out.levels[2][4] = missing_gain;
            if !matches!(
                self.session.unavailable(
                    &ticket,
                    if missing_gain == 3. {
                        "GAIN BELOW FLOOR"
                    } else if missing_gain == 4. {
                        "GAIN OUT OF RANGE"
                    } else {
                        "GAIN NOT MEASURED"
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
        let mut db = takes.iter().map(|g| g.gain_db).collect::<Vec<_>>();
        db.sort_by(f64::total_cmp);
        out.low = *db.first()?;
        out.high = *db.last()?;
        out.value = db[db.len() / 2];
        match (&m.reading, r.cell) {
            (
                Reading::Excess(Some(_)),
                Cell::Single(Family::Smpte | Family::TwinTone | Family::Alias),
            ) => {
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
            (Reading::Orders(rows), Cell::Single(Family::HarmonicSweep)) => {
                super::spectral::harmonics(&mut out, rows, 25)?
            }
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
                    if r.cell == Cell::Single(Family::Burst) {
                        26
                    } else {
                        19
                    },
                )?;
            }
            (Reading::AttackRelease(Some(trials)), Cell::Single(Family::AttackRelease)) => {
                out.dynamic(&trials.crossings, trials.rms.as_deref(), 21)?
            }
            (Reading::Pink(rows), Cell::Single(Family::Pink)) => {
                if rows.ticket != self.owner
                    || !rows
                        .capture
                        .iter()
                        .copied()
                        .eq(m.receipts.iter().map(|c| c.id))
                {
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
                out.kind = if matches!(r.cell, Cell::Gain(..)) {
                    11
                } else {
                    12
                };
                match g.gain {
                    Repeatability::Measured { db, .. } => out.value = db,
                    Repeatability::Varying { min_db, max_db } => {
                        out.low = min_db;
                        out.high = max_db;
                        out.levels[2][4] = 1.;
                    }
                    _ => out.levels[2][4] = missing_gain,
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
                out.qualifier = if matches!(r.cell, Cell::HistoryStatic(..)) {
                    4
                } else {
                    0
                };
                match verdict {
                    HistoryVerdict::Unknown => out.qualifier |= 8,
                    HistoryVerdict::Stable { .. } => {
                        if let Some(q) = takes.get(..3) {
                            out.low = q.iter().map(|t| t.gain_db).fold(f64::INFINITY, f64::min);
                            out.high = q
                                .iter()
                                .map(|t| t.gain_db)
                                .fold(f64::NEG_INFINITY, f64::max);
                        } else {
                            out.qualifier |= 8;
                        }
                    }
                    HistoryVerdict::History {
                        loud_minus_quiet_db,
                        ..
                    } => {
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
            if out.kind == 15 && out.qualifier & 11 == 0 {
                use kirin_measure::measure_presentation::MeasureState;
                match self
                    .session
                    .accepted_history(point)
                    .filter(|h| h.state == MeasureState::Measured)
                    .and_then(|h| h.value)
                    .filter(|v| (out.low..=out.high).contains(v))
                {
                    Some(value) => out.value = value,
                    None => out.qualifier |= 8,
                }
            }
            let selection = self.session.select(point)?;
            if self.session.remeasure(&selection)?.program_digest != out.digest {
                return None;
            }
        }
        Some(out)
    }
}
