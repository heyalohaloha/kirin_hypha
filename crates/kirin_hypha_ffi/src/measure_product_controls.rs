//! The result crossing is a summary, not an inferred quiet control. The
//! exact capture identities and owner epoch stay in the AUTO ledger.
use super::*;
use kirin_measure::measure_offline::harmonics::{repeatability, Harmonics, Level, Repeatability};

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
        if let Reading::Excess(None) = &m.reading {
            let kind = match r.cell {
                Cell::Single(Family::Smpte) => 37,
                Cell::Single(Family::TwinTone) => 38,
                Cell::Single(Family::Alias) => 39,
                _ => return None,
            };
            let why = "No repeatable result above the input floor";
            if !matches!(
                self.session
                    .unavailable_after_capture(self.owner, ticket, &traces, why.into()),
                Advance::More | Advance::Complete
            ) {
                return None;
            }
            self.missing = self.missing.checked_add(1)?;
            self.gaps |= reason(r.cell);
            out.kind = kind;

            return Some(out);
        }
        if let Reading::Quiet(Some((levels, floor))) = &m.reading {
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
            self.noise = Some((*floor, ticket.point.ordinal));
        } else {
            let reason = match (&m.reading, r.cell) {
                (
                    Reading::Column(None),
                    Cell::Single(Family::Left | Family::Right | Family::Mid | Family::Side),
                ) => "Missing independent stereo floor or column",
                (Reading::Quiet(None), Cell::Single(Family::NoiseFloor)) => {
                    "No stationary independent floor"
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
            out.kind = if matches!(&m.reading, Reading::Column(None)) {
                36
            } else {
                31
            };
        }
        Some(out)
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
    out.qualifier = match repeatability(values) {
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
            let mut actual = [db(values[0]?)?, db(values[1]?)?, db(values[2]?)?];
            actual.sort_by(f64::total_cmp);
            out.low = min_db;
            out.high = max_db;
            out.value = actual[1]; // observed THD/THD+N, not the unrelated gain median
            2
        }
        Repeatability::BelowFloor => 3,
        Repeatability::OutOfRange => 4,
        Repeatability::NotMeasured => return None,
    };
    out.levels[0][2] = a.band_high_hz;
    for (i, r) in a.harmonics.iter().enumerate() {
        if b.harmonics[i].order != r.order || c.harmonics[i].order != r.order || r.order != i + 2 {
            return None;
        }
        if let Repeatability::Measured { db, .. } =
            repeatability([a, b, c].map(|x| Some(x.harmonics[i].post_dbc)))
        {
            let row = out.curve.get_mut(i / 6)?;
            row[0] += f64::from(1u32 << (i % 6));
            row[1 + i % 6] = db;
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
    [out.low, out.value, out.high] = data.totals;
    out.curve[..count].copy_from_slice(&data.rows);
    if data.kind == 42 {
        out.folds.copy_from_slice(&data.map[..]);
    }
    Some(())
}
