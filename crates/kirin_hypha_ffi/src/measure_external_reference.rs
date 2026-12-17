//! Production measurements subtract the source floor of the actual
//! verified input. Separate controlled experiments are still distinct;
//! a product observation never authorizes or proves a path change.
use super::{
    alias, double, fold_channel, imd, imd_channel, ControlEvidence, Reading, VerifiedTake,
};
use kirin_measure::measure_offline::{
    aliasing::{analyze_folded_tone, analyze_folds_above_pre},
    harmonics::{repeatability, Level, Repeatability},
    intermodulation::{analyze_imd, analyze_imd_above_pre, ImdRecipe},
};

pub struct Excess {
    pub kind: u32,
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
fn totals(levels: [Level; 3]) -> Option<[f64; 3]> {
    measured(levels)?;
    let mut values = [0.; 3];
    for (x, dst) in levels.iter().zip(values.iter_mut()) {
        let Level::ObservedDb(v) = x else { return None };
        *dst = *v;
    }
    values.sort_by(f64::total_cmp);
    Some(values)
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
    let eval = |t: &VerifiedTake| {
        analyze_imd_above_pre(&input, &double(&t.post), f64::from(rate), bins, recipe).ok()
    };
    let (x, y, z) = (eval(a)?, eval(b)?, eval(c)?);
    let totals = totals([x.total_db, y.total_db, z.total_db])?;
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
        totals,
        rows,
        map: Box::new([[0.; 32]; 32]),
    })
}

pub(super) fn folds(takes: &[VerifiedTake], rate: u32, peak: f64, ceiling: f64) -> Option<Excess> {
    let [a, b, c] = consistent(takes, rate)?;
    if a.source().len() != 8192 * 16 {
        return None;
    }
    let mut rows = Vec::new();
    let mut map = Box::new([[0_f32; 32]; 32]);
    let mut max = None;
    let mut previous = 0;
    for i in 0usize..16 {
        let start = i * 8192;
        let range = start..start + 8192;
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
        let plan =
            alias::FoldStimulusPlan::prepare(rate, 8192, bin.try_into().ok()?, 64, peak, ceiling)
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
        if let Some(total) = totals([
            x.candidate_total_db,
            y.candidate_total_db,
            z.candidate_total_db,
        ]) {
            row[1] = 1.;
            row[2] = total[1];
            if max.is_none_or(|t: [f64; 3]| total[1] > t[1]) {
                max = Some(total)
            }
        }
        let mut masks = [0u32; 2];
        for ((u, v), w) in x.folds.iter().zip(&y.folds).zip(&z.folds) {
            if u.output_hz != v.output_hz
                || u.output_hz != w.output_hz
                || u.order != v.order
                || u.order != w.order
                || !(2..=64).contains(&u.order)
            {
                return None;
            }
            if let Some(db) = measured([u.relative_db, v.relative_db, w.relative_db]) {
                let bit = u.order - 2;
                masks[bit / 32] |= 1u32 << (bit % 32);
                map[2 * i + bit / 32][bit % 32] = db as f32;
            }
        }
        row[3] = f64::from(masks[0]);
        row[4] = f64::from(masks[1]);
        rows.push(row);
    }
    Some(Excess {
        kind: 42,
        totals: max?,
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
/// Check the baseline, bypass and oversampled legs against precisely the
/// same planned PRE. Aliasing is never asserted from projected bins alone.
pub(super) fn qualified_fold(
    takes: &[VerifiedTake],
    rate: u32,
    bin: u32,
    order: u32,
    peak: f64,
    ceiling: f64,
    c: &ControlEvidence<'_>,
) -> Option<Reading> {
    let [direct, main, oversampled] = takes else {
        return None;
    };
    if c.direct != Some(direct.id()) || c.oversampled != Some(oversampled.id()) {
        return None;
    }
    let plan = alias::FoldStimulusPlan::prepare(
        rate,
        main.source().len().try_into().ok()?,
        bin,
        order,
        peak,
        ceiling,
    )
    .ok()?;
    let proof = plan.render_offline().ok()?;
    if takes.iter().any(|t| t.source() != proof.samples()) {
        return None;
    }
    let projection = |t: &VerifiedTake| {
        analyze_folded_tone(
            &double(t.source()),
            &double(&t.post),
            rate as f64,
            bin as usize,
            order as usize,
        )
        .ok()
    };
    let before = projection(main)?;
    let after = projection(oversampled)?;
    let certified = plan.analyze_captured(
        alias::AliasObservedPaths {
            direct_control: fold_channel(direct),
            without_oversampling: fold_channel(main),
            with_oversampling: fold_channel(oversampled),
        },
        c.detection_floor?,
    )?;
    use kirin_measure::measure_harmonics::DistortionDbc;
    for entry in &certified {
        for (check, qualified) in [
            (&before, entry.without_oversampling),
            (&after, entry.with_oversampling),
        ] {
            let source = check
                .folds
                .iter()
                .find(|p| p.order == entry.order as usize)?;
            if (source.output_hz - entry.folded_hz).abs() > 1e-8 {
                return None;
            }
            if let Some(DistortionDbc::Observed(value)) = qualified {
                let Level::ObservedDb(real) = source.relative_db else {
                    return None;
                };
                if !value.is_finite() || !real.is_finite() || (value - real).abs() > 1e-7 {
                    return None;
                }
            }
        }
    }
    Some(Reading::Fold(certified))
}
