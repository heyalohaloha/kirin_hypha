//! The result crossing is a summary, not an inferred quiet control. The
//! exact capture identities and owner epoch stay in the AUTO ledger.
use super::*;
use kirin_measure::measure_offline::harmonics::{repeatability, Harmonics, Level, Repeatability};
#[path = "measure_product_distortion_settled.rs"]
mod settled;

pub(super) fn evidence(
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

/// A recipe whose test ran but offered nothing to measure. Every other missing
/// recipe could not be read. Counted here, so no screen has to match words.
#[derive(Clone, Copy)]
pub(super) enum Absent {
    GainTransition,
    StepPlateau,
    StepNearZero,
    StationaryFloor,
    SilentReturn,
    InputFloor,
}
impl Absent {
    pub(super) const ALL: [Self; 6] = [
        Self::GainTransition,
        Self::StepPlateau,
        Self::StepNearZero,
        Self::StationaryFloor,
        Self::SilentReturn,
        Self::InputFloor,
    ];
    /// The words kept in the saved file; unchanged.
    pub(super) const fn reason(self) -> &'static str {
        match self {
            Self::GainTransition => "No resolved gain transition",
            Self::StepPlateau => "No stable step or burst plateau",
            Self::StepNearZero => "Step ends near zero, no percentage",
            Self::StationaryFloor => "No stationary independent floor",
            Self::SilentReturn => "No stationary silent return",
            Self::InputFloor => "No repeatable result above the input floor",
        }
    }
}
pub(super) fn reason(cell: Cell) -> u32 {
    match cell {
        Cell::Single(Family::Hardware) => 1,
        Cell::Single(Family::Cpu) => 2,
        Cell::Single(Family::Smpte) => 4,
        Cell::Single(Family::TwinTone) => 8,
        Cell::Single(Family::Alias) => 16,
        _ => 0,
    }
}
impl Journey {
    pub(super) fn accept_control(
        &mut self,
        p: &ProductCapture,
        ticket: &RecipeTicket,
        m: &ObservedMetrics,
    ) -> Option<ResultPoint> {
        let r = &ticket.recipe;
        if m.receipts.len() != 3 {
            return None;
        }
        let mut traces = Vec::new();
        for t in &m.receipts {
            if t.first.epoch != p.spec.preparation
                || t.first.clock_id != p.spec.pair.clock
                || t.digest != r.program_digest
                || t.body_frames != r.frames
                || t.body_first < t.first.position
                || self.delay.is_some_and(|d| (t.lag_samples - d).abs() > 0.5)
            {
                return None;
            }
            traces.push(evidence(
                ticket,
                t.id,
                t.digest,
                t.first,
                t.body_first,
                t.body_frames,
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
            count: 3,
            ..Default::default()
        };
        if matches!(&m.reading, Reading::Excess(None))
            || matches!(&m.reading,Reading::Excess(Some(x)) if x.reason_code!=0)
        {
            let kind = match r.cell {
                Cell::Single(Family::Smpte) => 37,
                Cell::Single(Family::TwinTone) => 38,
                Cell::Single(Family::Alias) => 39,
                _ => return None,
            };
            let code = match &m.reading {
                Reading::Excess(Some(x)) => x.reason_code,
                _ => 0,
            };
            let why = match code {
                1 => "The value moved during the take, so one number would mislead.",
                2 => "Noise prevents a reliable single value.",
                _ => Absent::InputFloor.reason(),
            };
            if !matches!(
                self.session
                    .unavailable_after_capture(self.owner, ticket, &traces, why.into()),
                Advance::More | Advance::Complete
            ) {
                return None;
            }
            self.missing = self.missing.checked_add(1)?;
            self.unfound = self.unfound.checked_add(1)?;
            out.unfound = self.unfound;
            self.gaps |= reason(r.cell);
            out.kind = kind;
            out.qualifier = code;
            return Some(out);
        }
        if let Reading::Quiet(Some((levels, floor, digital_zero))) = &m.reading {
            if r.cell != Cell::Single(Family::NoiseFloor) {
                return None;
            }
            if !matches!(
                self.session
                    .accept_silent_return(self.owner, ticket, traces, *levels),
                Advance::More | Advance::Complete
            ) {
                return None;
            }
            let mut db = *levels;
            db.sort_by(f64::total_cmp);
            out.kind = 29;
            [out.low, out.value, out.high] = db;
            // A confirmed digital zero is a limit, not a measured noise level.
            if *digital_zero {
                out.qualifier = 3;
            }
            self.noise = Some((*floor, ticket.point.ordinal, *digital_zero));
        } else {
            let mut absent = false;
            let reason = match (&m.reading, r.cell) {
                (
                    Reading::Column(None),
                    Cell::Single(Family::Left | Family::Right | Family::Mid | Family::Side),
                ) => "Missing independent stereo floor or column",
                (Reading::Quiet(None), Cell::Single(Family::NoiseFloor)) => {
                    absent = true;
                    Absent::StationaryFloor.reason()
                }
                (
                    Reading::ToneGroup(None),
                    Cell::Single(Family::Harmonics18 | Family::Harmonics6 | Family::Thdn),
                ) => "No qualified tone, bound or control",
                _ => return None,
            };
            if !matches!(
                self.session.unavailable(ticket, reason.into()),
                Advance::More | Advance::Complete
            ) {
                return None;
            }
            self.missing = self.missing.checked_add(1)?;
            self.unfound = self.unfound.checked_add(u32::from(absent))?;
            out.kind = if matches!(&m.reading, Reading::Column(None)) {
                36
            } else {
                31
            };
        }
        Some(out)
    }
}

impl Journey {
    /// The three low takes. Their rows travel beside this point; here the takes
    /// are accounted for with the overall level each one returned.
    pub(super) fn accept_low(
        &mut self,
        p: &ProductCapture,
        ticket: &RecipeTicket,
        m: &ObservedMetrics,
    ) -> Option<ResultPoint> {
        let r = &ticket.recipe;
        let Reading::LowTake(family) = m.reading else {
            return None;
        };
        if r.cell != Cell::Single(family) || m.receipts.len() != 3 {
            return None;
        }
        let mut proof = Vec::new();
        let mut takes = Vec::new();
        for t in &m.receipts {
            if t.first.epoch != p.spec.preparation
                || t.first.clock_id != p.spec.pair.clock
                || t.digest != r.program_digest
                || t.body_frames != r.frames
                || t.body_first < t.first.position
                || self.delay.is_some_and(|d| (t.lag_samples - d).abs() > 0.5)
            {
                return None;
            }
            proof.push(evidence(
                ticket,
                t.id,
                t.digest,
                t.first,
                t.body_first,
                t.body_frames,
            )?);
            if let Some(gain_db) = t.gain_db.filter(|x| x.is_finite()) {
                takes.push(GridGainTake {
                    receipt: t.id,
                    gain_db,
                });
            }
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
            count: 3,
            kind: match family {
                Family::LowHarmonics => 45,
                Family::LowModulation => 46,
                Family::LowStep => 47,
                _ => return None,
            },
            ..Default::default()
        };
        let next = if takes.len() == 3 {
            let mut db: Vec<_> = takes.iter().map(|t| t.gain_db).collect();
            db.sort_by(f64::total_cmp);
            [out.low, out.value, out.high] = [db[0], db[1], db[2]];
            self.session.accept(session::ObservedMetrics {
                owner: self.owner,
                ticket: ticket.clone(),
                qualified: true,
                evidence: proof,
                takes,
            })
        } else {
            out.qualifier = 1;
            self.missing = self.missing.checked_add(1)?;
            self.unfound = self.unfound.checked_add(1)?;
            self.session
                .unavailable(ticket, "Nothing returned from the low take".into())
        };
        matches!(next, Advance::More | Advance::Complete).then_some(out)
    }
}

pub(in super::super) fn pack(out: &mut ResultPoint, data: &[Harmonics], kind: u32) -> Option<()> {
    let [a, b, c] = data else {
        return None;
    };
    if !data.iter().all(|v| {
        v.fundamental_hz == a.fundamental_hz
            && v.band_high_hz == a.band_high_hz
            && v.harmonics.len() == a.harmonics.len()
    }) {
        return None;
    }
    let db = |x: Level| match x {
        Level::ObservedDb(v) if v.is_finite() => Some(v),
        _ => None,
    };
    if let Some(reason) = [a, b, c]
        .iter()
        .map(|v| v.temporal_failure)
        .find(|&v| v != 0)
    {
        out.kind = kind;
        out.hz = a.fundamental_hz;
        out.qualifier = u32::from(reason);
        return Some(());
    }
    let noise = kind == 30;
    if noise {
        let bound = db(a.noise_floor_dbfs?)?;
        if db(b.noise_floor_dbfs?)? != bound || db(c.noise_floor_dbfs?)? != bound {
            return None;
        }
        out.measured_input = bound;
    }
    out.kind = kind;
    out.hz = a.fundamental_hz;
    let values = [a, b, c].map(|r| Some(if noise { r.thdn_db } else { r.thd_db }));
    out.qualifier = if let [Some(Level::ObservedDb(x)), Some(Level::ObservedDb(y)), Some(Level::ObservedDb(z))] =
        values
    {
        out.low = x.min(y).min(z);
        out.high = x.max(y).max(z);
        out.value =
            kirin_measure::measure_offline::distortion_settlement::power_mean_db([x, y, z])?;
        1
    } else {
        match repeatability(values) {
            Repeatability::Measured { db, spread_db } => {
                let mut actual = values.map(|v| {
                    v.and_then(|x| match x {
                        Level::ObservedDb(q) => Some(q),
                        _ => None,
                    })
                });
                if !spread_db.is_finite() || actual.iter().any(Option::is_none) {
                    return None;
                }
                actual.sort_by(|l, r| l.partial_cmp(r).unwrap_or(std::cmp::Ordering::Equal));
                out.low = actual[0]?;
                out.high = actual[2]?;
                out.value = db;
                1
            }
            Repeatability::Varying { min_db, max_db } => {
                // A take below the floor has no number; the others still do.
                let mut actual: Vec<f64> = values.into_iter().filter_map(|v| db(v?)).collect();
                actual.sort_by(f64::total_cmp);
                out.low = min_db;
                out.high = max_db;
                // observed THD/THD+N, not the unrelated gain median
                out.value = *actual.get(actual.len() / 2)?;
                2
            }
            Repeatability::BelowFloor => {
                out.value = [a, b, c]
                    .iter()
                    .filter_map(|r| {
                        if noise {
                            r.thdn_limit_db
                        } else {
                            r.thd_limit_db
                        }
                    })
                    .fold(None, |m: Option<f64>, v| Some(m.map_or(v, |m| m.max(v))))
                    .unwrap_or(0.);
                3
            }
            Repeatability::OutOfRange => 4,
            Repeatability::NotMeasured => return None,
        }
    };
    out.levels[0][2] = a.band_high_hz;
    settled::apply(out, [a, b, c], values, noise)?;
    if out.qualifier >= 5 {
        return Some(());
    }
    // A changing total does not prove that individual harmonic scalars
    // stayed stable; do not populate their bins with a fictitious number.
    if out.qualifier == 2 {
        return Some(());
    }
    for (i, r) in a.harmonics.iter().enumerate() {
        if b.harmonics[i].order != r.order || c.harmonics[i].order != r.order || r.order != i + 2 {
            return None;
        }
        use kirin_measure::measure_offline::distortion_settlement::{series, Nine};
        let windows = [a, b, c].map(|x| x.harmonic_windows.get(i).and_then(|q| q.as_ref()));
        let [Some((av, asig, h)), Some((bv, bsig, hb)), Some((cv, csig, hc))] = windows else {
            continue;
        };
        if h != hb
            || h != hc
            || !matches!(
                series([av, bv, cv], [asig, bsig, csig], *h),
                Nine::Single { .. }
            )
        {
            continue;
        }
        {
            let row = out.curve.get_mut(i / 6)?;
            row[0] += f64::from(1u32 << (i % 6));
            let qualified = [a, b, c].map(|x| x.harmonics[i].post_dbc);
            let [Level::ObservedDb(x), Level::ObservedDb(y), Level::ObservedDb(z)] = qualified
            else {
                return None;
            };
            row[1 + i % 6] =
                kirin_measure::measure_offline::distortion_settlement::power_mean_db([x, y, z])?;
        }
    }
    Some(())
}

/// Same product summary for AUTO and a verified remeasurement. The latter
/// cannot be used to update an old inventory or to create another receipt.
pub(in super::super) fn excess(
    out: &mut ResultPoint,
    reading: &Reading,
    cell: Option<Cell>,
) -> Option<()> {
    let Reading::Excess(Some(data)) = reading else {
        return None;
    };
    let (family, count) = match data.kind {
        40 => (Family::Smpte, 4),
        41 => (Family::TwinTone, 3),
        42 => (Family::Alias, 16),
        _ => return None,
    };
    if cell.is_some_and(|v| v != Cell::Single(family))
        || out.count != 3
        || data.total_state > 2
        || (data.total_reason > 2
            && !(data.kind != 42
                && data.total_state == 2
                && matches!(data.total_reason, 1 | 5 | 9)))
        || (data.total_state != 0
            && data.total_reason != 0
            && !(data.kind != 42
                && data.total_state == 2
                && matches!(data.total_reason, 1 | 5 | 9)))
        || data.rows.len() != count
        || !data.totals.iter().all(|v| v.is_finite())
        || data.totals[0] > data.totals[1]
        || data.totals[1] > data.totals[2]
        || !data.rows.iter().flatten().all(|x| x.is_finite())
        || !data.map.iter().flatten().all(|x| x.is_finite())
    {
        return None;
    }
    out.kind = data.kind;
    out.qualifier = count as u32;
    out.levels[0][0] = f64::from(data.total_state);
    out.levels[0][1] = f64::from(data.total_reason);
    [out.low, out.value, out.high] = data.totals;
    out.curve[..count].copy_from_slice(&data.rows);
    if data.kind == 42 {
        out.folds.copy_from_slice(&data.map[..]);
    }
    Some(())
}

#[cfg(test)]
#[path = "measure_product_controls_tests.rs"]
mod tests;
