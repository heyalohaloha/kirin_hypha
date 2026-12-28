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
    measure_probe_delay::same_path_samples,
    measure_probe_signal::program::{resolve_cell, ResolvedCell},
    measure_result_owner::MeasureTicket,
};
#[path = "measure_product_auto_begin.rs"]
pub(super) mod begin;
#[path = "measure_product_controls.rs"]
pub(super) mod controls;
#[path = "measure_product_resolve.rs"]
mod resolver;
#[path = "measure_product_resume.rs"]
pub(super) mod resume;
#[path = "measure_product_auto_unread.rs"]
pub(super) mod unread;
use begin::reference_of;
use controls::evidence;
include!("measure_product_auto_history.rs");
include!("measure_product_auto_journey.rs");
include!("measure_product_auto_sweep_missing.rs");
impl Journey {
    pub(super) fn accept(&mut self, p: &ProductCapture, m: ObservedMetrics) -> Option<ResultPoint> {
        if !self.matches(p) || self.owner != m.ticket || p.binding.trial().route != m.route {
            return None;
        }
        self.ready_dense = None;
        self.ready_added = None;
        let ticket = self.pending.take()?;
        let r = &ticket.recipe;
        if r.cell != Cell::Single(Family::Pink) {
            self.pending_dense = None;
        }
        if m.recipe_id != r.plan
            || r.plan.get() != p.spec.pair.plan
            || m.receipts.len() != r.cell.repeats()
            || m.receipts.last()?.id.get() != p.spec.pair.take
        {
            return None;
        }
        if matches!(m.reading, Reading::LowTake(_)) {
            return self.accept_low(p, &ticket, &m);
        }
        if matches!(
            m.reading,
            Reading::Excess(None)
                | Reading::Quiet(_)
                | Reading::ToneGroup(None)
                | Reading::Column(None)
        ) || matches!(&m.reading,Reading::Excess(Some(x)) if x.reason_code!=0)
        {
            return self.accept_control(p, &ticket, &m);
        }
        if matches!(
            &m.reading,
            Reading::UnqualifiedSweep | Reading::ClockUnstableSweep
        ) {
            return self.accept_missing_sweep(p, &ticket, &m);
        }
        if matches!(
            m.reading,
            Reading::TimeStep(None) | Reading::TimeStepNearZero | Reading::AttackRelease(None)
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
                // 2: the step's final value is too close to zero for a percentage.
                qualifier: if matches!(m.reading, Reading::TimeStepNearZero) {
                    2
                } else {
                    u32::from(burst)
                },
                ..Default::default()
            };
            if !matches!(
                self.session.unavailable(
                    &ticket,
                    match (attack, out.qualifier) {
                        (true, _) => controls::Absent::GainTransition,
                        (false, 2) => controls::Absent::StepNearZero,
                        _ => controls::Absent::StepPlateau,
                    }
                    .reason()
                    .into()
                ),
                Advance::More | Advance::Complete
            ) {
                return None;
            }
            self.missing = self.missing.checked_add(1)?;
            self.unfound = self.unfound.checked_add(1)?;
            return Some(out);
        }
        use kirin_measure::measure_offline::{harmonics::Repeatability, level_frequency::Unrested};
        let missing_gain = if let Reading::Grid(g) | Reading::StaticReady(g, ..) = &m.reading {
            match g.gain {
                // 7: too short to read. 8: noise keeps the takes from one value.
                Repeatability::NotMeasured if g.unrested == Some(Unrested::TooShort) => 7.,
                Repeatability::NotMeasured if g.unrested.is_some() => 8.,
                Repeatability::NotMeasured => 2.,
                Repeatability::BelowFloor => 3.,
                Repeatability::OutOfRange => 4.,
                _ => 0.,
            }
        } else {
            0.
        };
        let path = same_path_samples(p.table.rate_hz());
        let mut proof = vec![];
        let mut takes = vec![];
        for trace in &m.receipts {
            if trace.first.epoch != p.spec.preparation
                || trace.first.clock_id != p.spec.pair.clock
                || trace.body_frames != r.frames
                || trace.body_first < trace.first.position
                || self
                    .delay
                    .is_some_and(|d| (trace.lag_samples - d).abs() > path)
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
        if let Reading::StaticGap(input, spread, tail) = &m.reading {
            use crate::measure_display_ffi::recipes::StaticTail;
            use kirin_measure::measure_auto_inventory::session::bundle::file::moving_tail_reason;
            let reason = if let StaticTail::Moving(tail) = tail {
                moving_tail_reason(*tail)?
            } else if matches!(tail, StaticTail::Missing) {
                "NO USABLE TAIL".into()
            } else if spread.is_some() {
                "UNSETTLED".into()
            } else {
                "NO QUIET REFERENCE".into()
            };
            if !matches!(
                self.session.unavailable(&ticket, reason),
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
            match *tail {
                StaticTail::Legacy => {}
                StaticTail::Missing => out.qualifier = 2,
                StaticTail::Moving(gain) => {
                    out.qualifier |= 2;
                    out.value = gain;
                }
            }
            return Some(out);
        }
        if missing_gain != 0. && takes.len() != m.receipts.len() {
            let (Reading::Grid(g) | Reading::StaticReady(g, ..)) = &m.reading else {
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
            (Reading::Sync(read), Cell::Single(Family::Sync)) => {
                if self.delay.is_some() {
                    return None;
                }
                out.sync(read, 10)?;
                out.sync_clock(&m);
                self.delay = Some(read.middle);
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
                if f == Family::Thdn && self.noise.is_some_and(|(_, _, zero)| zero) {
                    out.levels[0][4] = 1.;
                }
            }
            (Reading::Orders(orders), Cell::Single(Family::HarmonicSweep)) => {
                super::spectral::auto_harmonics(&mut out, orders)?
            }
            (
                Reading::Sweep {
                    observations,
                    gain,
                    trace,
                    lag,
                    ..
                },
                Cell::Single(Family::Sweep),
            ) => {
                out.sweep(observations, gain, 23)?;
                super::spectral::sweep(
                    &mut out,
                    observations,
                    gain,
                    trace,
                    *lag,
                    p.spec.pair.pre.host.rate,
                )?;
                self.ready_added = super::added::AddedRead::new(
                    &out,
                    observations.each_ref().map(|t| t.added()),
                    *lag,
                    p.spec.pair.pre.host.rate,
                );
                self.pending_dense =
                    kirin_measure::measure_probe_response::log_sweep::dense::from_qualified(
                        self.owner,
                        observations,
                        gain,
                        p.spec.pair.pre.host.rate,
                    )
                    .map(|points| {
                        super::dense::PendingDense::new(
                            &out,
                            *lag,
                            p.spec.pair.pre.host.rate,
                            points,
                        )
                    });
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
                out.dynamic(trials, 21)?;
                out.levels[1][4] = f64::from(trials.shape);
            }
            (Reading::GainUnchanged(change), Cell::Single(Family::AttackRelease)) => {
                out.gain_unchanged(*change)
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
                self.ready_added =
                    super::added::AddedRead::pink(&out, rows, p.spec.pair.pre.host.rate);
                self.ready_dense = self
                    .pending_dense
                    .take()
                    .and_then(|dense| dense.qualify(&out, rows));
                self.attach_timing(&mut out);
            }
            (Reading::Grid(g) | Reading::StaticReady(g, ..), Cell::Gain(..) | Cell::Static(..)) => {
                if (g.hz - r.actual_hz).abs() > 1e-6 {
                    return None;
                }
                if !g.measured_pre_peak_dbfs.is_finite() {
                    return None;
                }
                out.measured_input = g.measured_pre_peak_dbfs;
                if let Cell::Gain(..) = r.cell {
                    out.distortion(&g.thd, g.thd_limit_db, p.spec.pair.pre.host.rate)?;
                }
                out.kind = if matches!(r.cell, Cell::Gain(..)) {
                    11
                } else {
                    12
                };
                if let Reading::StaticReady(_, delta, near) = &m.reading {
                    out.qualifier |= 4 | u32::from(*near); // static tail present / nearly settled
                    out.levels[2][2] = *delta;
                }
                out.gain(g);
            }
            (
                Reading::Levels {
                    trials,
                    true_peak,
                    post_clip_warning,
                },
                Cell::Single(f),
            ) if *true_peak == matches!(f, Family::TruePeak | Family::TruePeakPair) => {
                out.levels(trials, p.spec.pair.pre.host.rate, &m)?;
                if *true_peak && *post_clip_warning {
                    out.qualifier |= 4;
                }
                out.kind = match f {
                    Family::TruePeak => 14,
                    Family::Loudness => 16,
                    Family::TruePeakPair => 17,
                    _ => return None,
                };
            }
            (Reading::History(verdict), Cell::HistoryGain(..) | Cell::HistoryStatic(..)) => {
                let after_loud = matches!(r.cell, Cell::HistoryStatic(..));
                history_row(&mut out, verdict, after_loud, &takes)?;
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
