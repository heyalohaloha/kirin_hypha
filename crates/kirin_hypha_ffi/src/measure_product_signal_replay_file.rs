//! SIGNAL re-runs of an AUTO list condition (purpose 11–42) in the same v1
//! file as LEVEL. The plan names the signal that was emitted and the rows use
//! AUTO's names. A kind v1 cannot describe truthfully (STEP, BURST) and a
//! reading without a value give no file.
use super::super::super::super::handoff::metrics as auto_rows;
use super::super::super::Descriptor;
use super::super::{Reading, Repeatability, ResultPoint};
use crate::measure_display_ffi::recipes::ObservedMetrics;
use kirin_measure::{
    measure_completed_document::{completed_added_response_metric, completed_response_metric},
    measure_export::{Basis, Metric, Plan, PlotEvidence, PlotPoint, SignalKind, SyncPrefix},
    measure_presentation::MeasureState,
    measure_probe_response::log_sweep::FREQ,
    measure_probe_signal::{RESPONSE_FRAMES, SYNC_FRAMES},
    measure_purpose_plan::{imd::ImdDesignRecipe, time::DynamicsTimingPlan},
    measure_result_owner::MeasureTicket,
};
use std::num::{NonZeroU64, NonZeroU8};

/// The condition as AUTO's list names it.
fn condition(purpose: u32) -> &'static str {
    match purpose {
        11 => "LEVEL x FREQ",
        12 => "STATIC",
        13 => "PINK",
        14 => "TRUE PEAK",
        16 => "LOUDNESS",
        17 => "TRUE PEAK PAIR",
        21 => "ATTACK RELEASE",
        23 => "SWEEP",
        25 => "HARMONIC SWEEP",
        27 | 28 => "HARMONICS",
        32 => "STEREO L",
        33 => "STEREO R",
        34 => "STEREO M",
        35 => "STEREO S",
        40 => "SMPTE",
        41 => "TWIN",
        _ => "FOLD",
    }
}

/// The result kind a re-run of this AUTO condition must read as. Any other kind
/// is one of the readings without a value (or a condition v1 cannot describe).
fn readable(purpose: u32, kind: u32) -> bool {
    matches!(
        (purpose, kind),
        (11 | 12, 1 | 2)
            | (13, 7)
            | (14 | 17, 6)
            | (16, 5)
            | (21, 11)
            | (23, 13)
            | (25, 15)
            | (27 | 28, 27)
            | (32..=35, 32)
            | (40..=42, 40..=42)
    )
}

// STEP is a DC step and BURST is silence around ten cycles. v1 knows only
// sine, steps, sweep and pink, so no plan is written for them.
fn plan(d: &Descriptor, rate: u32, point: &ResultPoint) -> Option<Plan> {
    let mut frequencies = vec![];
    let mut levels = vec![d.peak];
    let mut step_frames = vec![];
    let signal = match d.purpose {
        11 | 12 | 14 | 27 | 28 => {
            frequencies.push(d.hz);
            SignalKind::Sine
        }
        17 => {
            frequencies.extend([d.hz - 1., d.hz + 1.]);
            SignalKind::Sine
        }
        40 | 41 => {
            let kind = if d.purpose == 40 {
                ImdDesignRecipe::LowHighSidebands
            } else {
                ImdDesignRecipe::ClosePairDifference
            };
            // One second of frames: every analysis bin is its frequency in Hz.
            let recipe = kind.prepare(rate, rate, d.peak).ok()?;
            frequencies.extend(recipe.analysis_bins().0.map(|hz| hz as f64));
            SignalKind::Sine
        }
        // Sixteen coherent tones one after another, as the emitted table read them.
        42 => {
            frequencies.extend(point.curve.get(..16)?.iter().map(|row| row[0]));
            SignalKind::Sweep
        }
        23 | 25 | 32..=35 => SignalKind::Sweep,
        13 | 16 => SignalKind::Pink,
        21 => {
            let dynamics =
                DynamicsTimingPlan::prepare(rate, 1000, [-30., -6.], d.peak, NonZeroU8::new(3)?)
                    .ok()?;
            let windows = dynamics.body_windows();
            let (_, carrier, [low, high], ..) = dynamics.settings();
            frequencies.push(f64::from(carrier));
            levels = vec![low, high, low];
            step_frames = [
                windows.initial_low,
                windows.attack_and_high,
                windows.release_and_final_low,
            ]
            .map(|w| w.end - w.start)
            .to_vec();
            SignalKind::Steps
        }
        _ => return None,
    };
    Some(Plan {
        id: format!("signal-{}", d.id),
        signal: Some(signal),
        seed: Some(d.seed),
        levels_dbfs: levels,
        frequencies_hz: frequencies,
        step_frames,
        sync_prefix: Some(SyncPrefix {
            frames: SYNC_FRAMES,
            peak_dbfs: -60.,
        }),
        duration_samples: u64::from(d.frames),
        repeats: d.repeats.try_into().ok()?,
        delay_samples: None,
        calibration_id: None,
    })
}

/// The row AUTO would have recorded for the same three takes.
fn auto_point(
    d: &Descriptor,
    point: &ResultPoint,
    m: &ObservedMetrics,
    rate: u32,
) -> Option<ResultPoint> {
    let mut out = *point;
    out.kind = d.purpose;
    out.peak = d.peak;
    match &m.reading {
        Reading::Grid(g) if matches!(d.purpose, 11 | 12) => {
            out.qualifier = 0;
            out.levels = Default::default();
            out.measured_input = g.measured_pre_peak_dbfs;
            match g.gain {
                Repeatability::Measured { db, .. } => {
                    let mut takes = [db; 3];
                    for (take, receipt) in takes.iter_mut().zip(m.receipts.iter()) {
                        *take = receipt.gain_db?;
                    }
                    takes.sort_by(f64::total_cmp);
                    out.value = db;
                    [out.low, out.high] = [takes[0], takes[2]];
                }
                Repeatability::Varying { .. } => out.levels[2][4] = 1.,
                _ => return None,
            }
            if d.purpose == 11 {
                out.distortion(&g.thd, g.thd_limit_db, rate)?;
            }
        }
        Reading::AttackRelease(Some(times)) => out.levels[1][4] = f64::from(times.shape),
        _ => (),
    }
    Some(out)
}

// The same limits as the v1 reader's `declared_spread_limit`, by unit.
fn spread_limit(unit: &str) -> Option<f64> {
    match unit {
        "dB" | "dBu" | "dBFS" | "dBTP" => Some(0.05),
        "samples" => Some(1.),
        _ => None,
    }
}

/// AUTO calls up to 0.1 dB measured; v1 does not. Such a row is written as
/// varying with the observed ends and the observed median, keeping its spread.
fn v1_row(
    row: kirin_measure::measure_auto_inventory::session::bundle::file::Metric,
    ends: [f64; 2],
    aligned: Basis,
) -> Metric {
    let mut out = Metric {
        id: row.name.into(),
        unit: row.unit.into(),
        value: row.value,
        basis: if row.basis == "raw" {
            Basis::Raw
        } else {
            aligned
        },
        spread: row.spread,
        state: row.state,
        evidence: None,
        curve: vec![],
    };
    let wide = out.state == MeasureState::Measured
        && spread_limit(row.unit)
            .zip(out.spread)
            .is_some_and(|(limit, spread)| spread > limit);
    let range = if wide {
        out.state = MeasureState::Varying;
        Some(ends)
    } else {
        row.range
    };
    if let (MeasureState::Varying, Some([a, b])) = (out.state, range) {
        let value = out.value.unwrap_or(a);
        let (min, max) = (a.min(b).min(value), a.max(b).max(value));
        out.spread = Some(max - min);
        out.evidence = Some(PlotEvidence::Varying { min, max });
    }
    out
}

/// A planned frequency with what was read there. Nothing read is not zero.
fn at(hz: f64, value: Option<f64>, rate: u32) -> PlotPoint {
    let state = if hz > f64::from(rate) / 2. {
        MeasureState::OutOfRange
    } else if value.is_some() {
        MeasureState::Measured
    } else {
        MeasureState::NotMeasured
    };
    PlotPoint {
        frequency_hz: hz,
        value: value.filter(|_| state == MeasureState::Measured),
        spread: None,
        state,
        evidence: None,
    }
}

fn curve(id: &str, unit: &str, basis: Basis, points: Vec<PlotPoint>) -> Metric {
    Metric {
        id: id.into(),
        unit: unit.into(),
        value: None,
        basis,
        spread: None,
        state: MeasureState::NotMeasured,
        evidence: None,
        curve: points,
    }
}

/// One axis of a stereo sweep, as its frequency table holds it. Column 0 says
/// what was read: 2 and 4 the direct and cross path, 8 the crosstalk. When
/// column 10 is 1 the phases have their own bits (16, 32) and 64 or 128 marks a
/// path whose tail was cut. A quantity that is a range and not one value sets
/// bit 1 << k in column 8 (k: its place below), with the low end in
/// `folds[2k]` and the high end in `folds[2k + 1]` at the same frequency.
/// Angles are stored in degrees, not wrapped again.
fn stereo(point: &ResultPoint, rate: u32) -> Vec<(&'static str, &'static str, Vec<PlotPoint>)> {
    // id, unit, bit, bit with its own witness, column, cut-tail bits
    [
        ("direct_gain", "dB", 2, 2, 2, 64),
        ("direct_phase", "deg", 2, 16, 3, 64),
        ("cross_gain", "dB", 4, 4, 4, 128),
        ("cross_phase", "deg", 4, 32, 5, 128),
        ("xt", "dB", 8, 8, 6, 64 | 128),
    ]
    .into_iter()
    .enumerate()
    .map(|(k, (id, unit, bit, witnessed, index, tail))| {
        let degrees = |v: f64| if unit == "deg" { v.to_degrees() } else { v };
        let points = point.curve[..FREQ.len()]
            .iter()
            .zip(FREQ)
            .enumerate()
            .map(|(i, (row, hz))| {
                let (mask, marked) = (row[0] as u32, row[10] == 1.);
                let ranged = row[8] as u32 & (1 << k) != 0;
                let read = !ranged && mask & if marked { witnessed } else { bit } != 0;
                let mut out = at(hz, read.then_some(degrees(row[index])), rate);
                if ranged {
                    let [min, max] =
                        [2 * k, 2 * k + 1].map(|c| degrees(f64::from(point.folds[c][i])));
                    if out.state != MeasureState::OutOfRange
                        && min.is_finite()
                        && max.is_finite()
                        && min <= max
                    {
                        out.state = MeasureState::Varying;
                        out.evidence = Some(PlotEvidence::Varying { min, max });
                    }
                } else if !read && marked && mask & tail != 0 {
                    out.state = MeasureState::OutOfRange;
                }
                out
            })
            .collect();
        (id, unit, points)
    })
    .collect::<Vec<_>>()
}

fn read_any(points: &[PlotPoint]) -> bool {
    points
        .iter()
        .any(|p| p.value.is_some() || p.evidence.is_some())
}

/// The frequency readings of this very result, as far as v1 can hold them.
/// Time responses have no frequency axis and stay numbers only.
fn curves(
    rows: &mut Vec<Metric>,
    point: &ResultPoint,
    reading: &Reading,
    ticket: Option<MeasureTicket>,
    rate: u32,
    aligned: Basis,
) -> Option<()> {
    // One flagged column of the 31-row screen table.
    let column = |flag: u32, index: usize| -> Vec<PlotPoint> {
        point.curve[..FREQ.len()]
            .iter()
            .zip(FREQ)
            .map(|(row, hz)| {
                let read = row[0] as u32 & flag != 0;
                at(hz, read.then_some(row[index]), rate)
            })
            .collect()
    };
    let mut add = |id: &str, unit: &str, points: Vec<PlotPoint>| {
        if !read_any(&points) {
            return;
        }
        // A summary row of the same name keeps its value and takes the curve.
        match rows.iter_mut().find(|row| row.id == id) {
            Some(row) => row.curve = points,
            None => rows.push(curve(id, unit, aligned, points)),
        }
    };
    match point.kind {
        13 => {
            add("min_coherence", "ratio", column(16, 2));
            add("response", "dB", column(32, 9));
        }
        23 => {
            let Reading::Sweep { observations, .. } = reading else {
                return None;
            };
            let [a, b, c] = observations;
            let epoch = NonZeroU64::new(point.plan)?;
            if let Some(mut response) = completed_response_metric(ticket?, [a, b, c], epoch).ok()? {
                // The planned frequencies only, not every bin of the transform.
                let df = f64::from(rate) / f64::from(RESPONSE_FRAMES);
                let mut picked: Vec<usize> =
                    FREQ.iter().map(|hz| (hz / df).round() as usize).collect();
                picked.dedup();
                response.curve = picked
                    .into_iter()
                    .filter_map(|i| response.curve.get(i).cloned())
                    .collect();
                rows.push(response);
                // A metric of its own, after it: the response keeps its rows.
                rows.extend(completed_added_response_metric(ticket?, [a, b, c], epoch).ok()?);
            }
        }
        25 => {
            for (n, id) in ["h2", "h3", "h4", "h5"].into_iter().enumerate() {
                add(id, "dBc", column(1 << n, 2 + n));
            }
        }
        27 | 28 => {
            // Orders of one tone: order i + 2 sits at (i + 2) × the fundamental.
            let points = (0..point.curve.len() * 6)
                .filter(|i| point.curve[i / 6][0] as u32 & (1 << (i % 6)) != 0)
                .map(|i| {
                    let hz = (i + 2) as f64 * point.hz;
                    at(hz, Some(point.curve[i / 6][1 + i % 6]), rate)
                })
                .collect();
            add("harmonics", "dBc", points);
        }
        32..=35 => {
            for (id, unit, points) in stereo(point, rate) {
                add(id, unit, points);
            }
        }
        // State 0 shows no line on the screen, so the file holds none.
        40..=42 if point.levels[0][0] != 0. => {
            let mut points: Vec<PlotPoint> = point
                .curve
                .get(..point.qualifier as usize)?
                .iter()
                .map(|row| at(row[0], (row[1] == 1.).then_some(row[2]), rate))
                .collect();
            points.sort_by(|a, b| a.frequency_hz.total_cmp(&b.frequency_hz));
            points.dedup_by(|a, b| a.frequency_hz == b.frequency_hz);
            add("excess", "dBc", points);
        }
        _ => (),
    }
    Some(())
}

/// Plan, condition name and rows of one finished re-run. None: nothing to save.
pub(super) fn document(
    d: &Descriptor,
    point: &ResultPoint,
    m: &ObservedMetrics,
    rate: u32,
) -> Option<(Plan, &'static str, Vec<Metric>)> {
    if !readable(d.purpose, point.kind) {
        return None;
    }
    let auto = auto_point(d, point, m, rate)?;
    let plan = plan(d, rate, &auto)?;
    let mut lags: Vec<f64> = m.receipts.iter().map(|t| t.lag_samples).collect();
    lags.sort_by(f64::total_cmp);
    let aligned = Basis::Aligned {
        delay_samples: *lags.get(lags.len() / 2)?,
    };
    let rows = saved_rows(&auto, &m.reading, Some(m.ticket), rate, aligned)?;
    Some((plan, condition(d.purpose), rows))
}

/// The rows of the file for one AUTO-shaped point. None: nothing to save.
fn saved_rows(
    auto: &ResultPoint,
    reading: &Reading,
    ticket: Option<MeasureTicket>,
    rate: u32,
    aligned: Basis,
) -> Option<Vec<Metric>> {
    let mut rows: Vec<Metric> = auto_rows(auto)
        .into_iter()
        .map(|row| v1_row(row, [auto.low, auto.high], aligned))
        .collect();
    curves(&mut rows, auto, reading, ticket, rate, aligned)?;
    // A residual reading is shown with its state, so it is saved without a value too.
    (any_value(&rows) || matches!(auto.kind, 40..=42)).then_some(rows)
}

/// Save is offered only for something that was read: a number, a floor, a
/// variation or a point of a curve.
fn any_value(rows: &[Metric]) -> bool {
    rows.iter().any(|row| {
        row.value.is_some()
            || matches!(row.state, MeasureState::Varying | MeasureState::BelowFloor)
            || read_any(&row.curve)
    })
}

#[cfg(test)]
#[path = "measure_product_signal_replay_rows_tests.rs"]
mod tests;
