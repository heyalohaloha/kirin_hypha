//! Production measurements subtract the source floor of the actual
//! verified input. Separate controlled experiments are still distinct;
#[path = "measure_imd_axes.rs"]
mod imd_axes;
use super::{
    alias, double, fold_channel, imd, imd_channel, ControlEvidence, Reading, VerifiedTake,
};
use imd_axes::missing_imd_axes;
use kirin_measure::measure_offline::{
    aliasing::{analyze_folded_tone, analyze_folds_above_pre},
    harmonics::{repeatability, Level, Repeatability},
    intermodulation::{analyze_imd, analyze_imd_above_pre, ImdRecipe},
};

pub struct Excess {
    pub kind: u32,
    /// 0 ordinary; 1 movement; 2 uncertainty. Never a stored number.
    pub reason_code: u32,
    pub total_state: u32,
    pub total_reason: u32,
    pub totals: [f64; 3],
    pub rows: Vec<[f64; 11]>,
    // Per dwell, slot order-2, as dBc. Only the two 32-bit masks in
    // rows[i][3..=4] establish validity; silence is not 0 dBc.
    pub map: Box<[[f32; 32]; 32]>,
}
fn measured(levels: [Level; 3]) -> Option<f64> {
    match repeatability(levels.map(Some)) {
        Repeatability::Measured { db, .. } if db.is_finite() => Some(db),
        _ => None,
    }
}
fn consistent(takes: &[VerifiedTake], fs: u32) -> Option<[&VerifiedTake; 3]> {
    let [a, b, c] = takes else { return None };
    if takes.iter().any(|t| {
        !t.live()
            || t.sealed.sample_rate_hz() != fs
            || t.plan.channel != 0
            || t.plan.digest != a.plan.digest
            || t.source() != a.source()
            || t.source().len() != t.post.len()
    }) || a.id() == b.id()
        || a.id() == c.id()
        || b.id() == c.id()
    {
        return None;
    }
    Some([a, b, c])
}
pub(super) fn pair(
    takes: &[VerifiedTake],
    rate: u32,
    kind: imd::ImdDesignRecipe,
    peak: f64,
) -> Option<Excess> {
    let [a, b, c] = consistent(takes, rate)?;
    let plan = kind.prepare(rate, rate, peak).ok()?;
    let expected = plan.render_offline(imd::ImdStimulus::BothCarriers);
    if expected.len() != a.source().len()
        || expected
            .iter()
            .zip(a.source())
            .any(|(&x, &y)| (x as f32).to_bits() != y.to_bits())
    {
        return None;
    }
    let (code, bins, recipe) = match kind {
        imd::ImdDesignRecipe::LowHighSidebands => (40, [60, 7000], ImdRecipe::Smpte),
        imd::ImdDesignRecipe::ClosePairDifference => (41, [19000, 20000], ImdRecipe::Difference),
    };
    let input = double(a.source());
    let returns = [a, b, c].map(|t| double(&t.post));
    // Keep the exact full source/shape admission; its averaged numeric
    // result is not the settled output of this measurement.
    for post in &returns {
        analyze_imd_above_pre(&input, post, f64::from(rate), bins, recipe).ok()?;
    }
    use kirin_measure::measure_offline::imd_temporal::{analyze_three_with_range, ImdTemporal};
    // Three independent qualified tail windows; no fake numeric floor.
    let all_floor = returns.iter().all(|post| {
        (0..3).rev().all(|slot| {
            kirin_measure::measure_offline::imd_temporal::settled_window_read(
                &input,
                post,
                f64::from(rate),
                recipe,
                slot,
            )
            .is_some_and(|r| {
                matches!(r.total_db, Level::BelowFloor)
                    && r.components
                        .iter()
                        .all(|c| matches!(c.relative_db, Level::BelowFloor))
            })
        })
    });
    if all_floor {
        let floor = kirin_measure::measure_offline::imd_temporal::settled_last_read(
            &input,
            &returns[0],
            f64::from(rate),
            recipe,
        )?;
        let rows = floor
            .components
            .iter()
            .map(|c| {
                let mut r = [0.; 11];
                r[0] = c.hz;
                r
            })
            .collect();
        return Some(Excess {
            kind: code,
            reason_code: 0,
            total_state: 0,
            total_reason: 1,
            totals: [0.; 3],
            rows,
            map: Box::new([[0.; 32]; 32]),
        });
    }
    let (obs, range) = analyze_three_with_range(
        returns.each_ref().map(|v| v.as_slice()),
        f64::from(rate),
        recipe,
        0.5,
    );
    let temporal = match obs {
        ImdTemporal::SingleAllowed => 0,
        ImdTemporal::Varying => 1,
        ImdTemporal::NoiseRange => 9,
        ImdTemporal::Moved => 1,
        ImdTemporal::Unsettled => 5,
        ImdTemporal::TooShort | ImdTemporal::Insufficient => 2,
    };
    if temporal == 2 {
        return Some(Excess {
            kind: code,
            reason_code: temporal,
            total_state: 0,
            total_reason: 0,
            totals: [0.; 3],
            rows: Vec::new(),
            map: Box::new([[0.; 32]; 32]),
        });
    }
    if matches!(temporal, 1 | 5 | 9) {
        let [a, b] = range?;
        let [low, high] = kirin_measure::measure_offline::distortion_settlement::outward(a, b)?;
        return Some(Excess {
            kind: code,
            reason_code: 0,
            total_state: 2,
            total_reason: temporal,
            totals: [low, low, high], // range only; no invented scalar
            rows: missing_imd_axes(code),
            map: Box::new([[0.; 32]; 32]),
        });
    }
    let read = |post: &[f64]| {
        kirin_measure::measure_offline::imd_temporal::settled_last_read(
            &input,
            post,
            f64::from(rate),
            recipe,
        )
    };
    let (Some(x), Some(y), Some(z)) = (read(&returns[0]), read(&returns[1]), read(&returns[2]))
    else {
        return Some(Excess {
            kind: code,
            reason_code: 2,
            total_state: 0,
            total_reason: 0,
            totals: [0.; 3],
            rows: Vec::new(),
            map: Box::new([[0.; 32]; 32]),
        });
    };
    let (totals, total_state) = if let [Level::ObservedDb(x), Level::ObservedDb(y), Level::ObservedDb(z)] =
        [x.total_db, y.total_db, z.total_db]
    {
        (
            [
                x.min(y).min(z),
                kirin_measure::measure_offline::distortion_settlement::power_mean_db([x, y, z])?,
                x.max(y).max(z),
            ],
            1,
        )
    } else {
        ([0.; 3], 0)
    };
    if x.components.len() != y.components.len() || y.components.len() != z.components.len() {
        return None;
    }
    let mut rows = Vec::new();
    for ((u, v), w) in x.components.iter().zip(&y.components).zip(&z.components) {
        if u.hz != v.hz || u.hz != w.hz {
            return None;
        }
        let mut row = [0.; 11];
        row[0] = u.hz;
        if let Some(db) = measured([u.relative_db, v.relative_db, w.relative_db]) {
            row[1] = 1.;
            row[2] = db;
        }
        rows.push(row)
    }
    Some(Excess {
        kind: code,
        reason_code: 0,
        total_state,
        total_reason: 0,
        totals,
        rows,
        map: Box::new([[0.; 32]; 32]),
    })
}

pub(super) fn folds(takes: &[VerifiedTake], rate: u32, peak: f64, ceiling: f64) -> Option<Excess> {
    let [a, b, c] = consistent(takes, rate)?;
    use kirin_measure::measure_probe_signal::program::fold_margin;
    if fold_margin::method(rate, a.source().len()) != Some(fold_margin::ReadMethod::SettledMargins)
    {
        return None; // legacy saved numbers remain readable, never remeasure as settled
    }
    let mut rows = Vec::new();
    let mut map = Box::new([[0_f32; 32]; 32]);
    let mut dwell_evidence = Vec::new();
    let mut previous = 0;
    for i in 0..fold_margin::DWELLS {
        let range = fold_margin::read_window(rate, i)?;
        let pre = a.source().get(range.clone())?;
        let bin = pre
            .iter()
            .zip(pre.iter().cycle().skip(1))
            .filter(|&(u, v)| *u <= 0. && *v > 0.)
            .count();
        if bin <= previous {
            return None;
        }
        previous = bin;
        let plan = alias::FoldStimulusPlan::prepare(
            rate,
            fold_margin::FFT_FRAMES as u32,
            bin.try_into().ok()?,
            64,
            peak,
            ceiling,
        )
        .ok()?;
        if plan.render_offline().ok()?.samples() != pre {
            return None;
        }
        let input = double(pre);
        let eval = |t: &VerifiedTake| {
            analyze_folds_above_pre(
                &input,
                &double(t.post.get(range.clone())?),
                f64::from(rate),
                bin,
                64,
            )
            .ok()
        };
        let (x, y, z) = (eval(a)?, eval(b)?, eval(c)?);
        if x.folds.len() != y.folds.len()
            || y.folds.len() != z.folds.len()
            || x.input_hz != y.input_hz
            || y.input_hz != z.input_hz
        {
            return None;
        }
        let mut row = [0.; 11];
        row[0] = x.input_hz;
        row[5] = bin as f64;
        use kirin_measure::measure_offline::fold_repeat::{
            compare, uncertainty, FoldDwell, FoldRepeat,
        };
        let p = [&x, &y, &z];
        let sigma = [a, b, c]
            .iter()
            .zip(p)
            .map(|(t, p)| uncertainty(&double(t.post.get(range.clone())?), f64::from(rate), bin, p))
            .collect::<Option<Vec<_>>>()?;
        let levels = [
            x.candidate_total_db,
            y.candidate_total_db,
            z.candidate_total_db,
        ];
        let observed = compare(levels, [sigma[0].total, sigma[1].total, sigma[2].total]);
        let _candidate = match observed {
            FoldRepeat::Measured { db } => {
                row[1] = 1.;
                row[2] = db;
                let mut v = levels.map(|x| match x {
                    Level::ObservedDb(db) => db,
                    _ => f64::NAN,
                });
                v.sort_by(f64::total_cmp);
                row[6] = v[0];
                row[7] = v[2];
                Some((v, 1))
            }
            FoldRepeat::Varying { low, high } => {
                row[6] = low;
                row[7] = high;
                Some(([low, (low + high) / 2., high], 2))
            }
            _ => None,
        };
        dwell_evidence.push(FoldDwell {
            hz: x.input_hz,
            values: levels,
            sigma: [sigma[0].total, sigma[1].total, sigma[2].total],
            upper: [x.limit_db, y.limit_db, z.limit_db],
        });
        let mut masks = [0u32; 2];
        for (order_index, ((u, v), w)) in x.folds.iter().zip(&y.folds).zip(&z.folds).enumerate() {
            if u.output_hz != v.output_hz
                || u.output_hz != w.output_hz
                || u.order != v.order
                || u.order != w.order
                || !(2..=64).contains(&u.order)
            {
                return None;
            }
            if let FoldRepeat::Measured { db } = compare(
                [u.relative_db, v.relative_db, w.relative_db],
                [
                    sigma[0].orders[order_index],
                    sigma[1].orders[order_index],
                    sigma[2].orders[order_index],
                ],
            ) {
                let bit = u.order - 2;
                masks[bit / 32] |= 1u32 << (bit % 32);
                map[2 * i + bit / 32][bit % 32] = db as f32;
            }
        }
        row[3] = f64::from(masks[0]);
        row[4] = f64::from(masks[1]);
        rows.push(row);
    }
    let summary = kirin_measure::measure_offline::fold_repeat::maximum(&dwell_evidence);
    let total_state = summary.state;
    Some(Excess {
        kind: 42,
        reason_code: 0,
        total_state,
        total_reason: summary.reason,
        totals: summary.values,
        rows,
        map,
    })
}
pub(super) fn qualified_pair(
    takes: &[VerifiedTake],
    rate: u32,
    peak: f64,
    kind: imd::ImdDesignRecipe,
    c: &ControlEvidence<'_>,
) -> Option<Reading> {
    let [main, lower, upper, direct] = takes else {
        return None;
    };
    if c.direct != Some(direct.id()) {
        return None;
    }
    let p = kind
        .prepare(rate, main.source().len().try_into().ok()?, peak)
        .ok()?;
    use self::imd::ImdStimulus::*;
    for (x, stim) in takes
        .iter()
        .zip([BothCarriers, LowerOnly, UpperOnly, BothCarriers])
    {
        let planned = p.render_offline(stim);
        if x.source().len() != planned.len()
            || x.source()
                .iter()
                .zip(planned.iter())
                .any(|(&a, &b)| a.to_bits() != (b as f32).to_bits())
        {
            return None;
        }
    }
    let (bins, _) = p.analysis_bins();
    let basis = match kind {
        imd::ImdDesignRecipe::LowHighSidebands => ImdRecipe::Smpte,
        imd::ImdDesignRecipe::ClosePairDifference => ImdRecipe::Difference,
    };
    let candidates = analyze_imd(
        &double(main.source()),
        &double(&main.post),
        rate as f64,
        bins,
        basis,
    )
    .ok()?;
    let certified = p.analyze_captured(
        imd::ImdObservedControls {
            both: imd_channel(main),
            lower_only: imd_channel(lower),
            upper_only: imd_channel(upper),
            bypass_both: imd_channel(direct),
        },
        c.detection_floor?,
    )?;
    if candidates.components.len() != certified.products.len() {
        return None;
    }
    for (m, control) in candidates.components.iter().zip(&certified.products) {
        if (m.hz - f64::from(control.frequency_hz)).abs() > 1e-8 {
            return None;
        }
        if let Some(value) = control.dbc {
            let Level::ObservedDb(real) = m.relative_db else {
                return None;
            };
            if !value.is_finite() || !real.is_finite() || (real - value).abs() > 1e-7 {
                return None;
            }
        }
    }
    Some(Reading::Imd(certified))
}
include!("measure_external_reference_fold.rs");
