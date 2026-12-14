//! Matched observations are necessary but never sufficient to identify an
//! IMD product or alias. The repeated main path cannot fill any control slot.
//! The caller owns the receipts and permits; there is no route switching here.
use super::{alias, double, fold_channel, imd, imd_channel, ControlEvidence, Reading, VerifiedTake};
use kirin_measure::measure_offline::{
    aliasing::{analyze_folded_tone, AliasMapPoint},
    harmonics::{repeatability, Level, Repeatability},
    intermodulation::{analyze_imd, Imd, ImdRecipe},
};

fn tone_pair(t: &VerifiedTake, kind: imd::ImdDesignRecipe, rate: u32) -> Option<Imd> {
    let n = u32::try_from(t.source().len()).ok()?;
    // The peak is not inferred here and no table is emitted. Integer bins
    // are derived solely from rate and aperture. The actual source is
    // already bound to its immutable program and verified carrier digest.
    let (bins, recipe) = match kind {
        imd::ImdDesignRecipe::LowHighSidebands => ([60, 7000], ImdRecipe::Smpte),
        imd::ImdDesignRecipe::ClosePairDifference => ([19000, 20000], ImdRecipe::Difference),
    };
    if rate != n {
        return None;
    }
    analyze_imd(&double(t.source()), &double(&t.post), f64::from(rate), bins, recipe).ok()
}
fn settled(samples: [Level; 3]) -> bool {
    matches!(repeatability(samples.map(Some)), Repeatability::Measured { .. })
}
/// Only the count of repeatable projected lines may be used as diagnostic
/// information before controls. No unqualified amplitude leaves here.
pub(super) fn unresolved_pair(takes: &[VerifiedTake], rate: u32, kind: imd::ImdDesignRecipe) -> Option<u32> {
    let [a, b, c] = takes else { return None };
    let [a, b, c] = [
        tone_pair(a, kind, rate)?,
        tone_pair(b, kind, rate)?,
        tone_pair(c, kind, rate)?,
    ];
    if a.components.len() != b.components.len() || a.components.len() != c.components.len() {
        return None;
    }
    let mut count = 0;
    for (x, (y, z)) in a.components.iter().zip(b.components.iter().zip(&c.components)) {
        if x.hz != y.hz || x.hz != z.hz {
            return None;
        }
        if settled([x.relative_db, y.relative_db, z.relative_db]) {
            count += 1
        }
    }
    Some(count)
}
fn projection(t: &VerifiedTake, rate: u32, start: usize, bin: usize) -> Option<AliasMapPoint> {
    let range = start..start.checked_add(8192)?;
    analyze_folded_tone(
        &double(t.source().get(range.clone())?),
        &double(t.post.get(range)?),
        rate as f64,
        bin,
        64,
    )
    .ok()
}
pub(super) fn unresolved_alias(takes: &[VerifiedTake], rate: u32, peak: f64, ceiling: f64) -> Option<u32> {
    let [a, b, c] = takes else { return None };
    if a.source().len() != 8192 * 16 {
        return None;
    }
    let mut count = 0;
    for i in 0..16 {
        let start = i as usize * 8192;
        let pre = a.source().get(start..start + 8192)?;
        // Count positive-going crossings over the circular, integer-period
        // input to identify the carrier, then verify the complete table.
        let bin = pre
            .iter()
            .zip(pre.iter().cycle().skip(1))
            .filter(|&(u, v)| *u <= 0. && *v > 0.)
            .count();
        let plan = alias::FoldStimulusPlan::prepare(rate, 8192, bin.try_into().ok()?, 64, peak, ceiling).ok()?;
        if plan.render_offline().ok()?.samples() != pre {
            return None;
        }
        let [x, y, z] = [
            projection(a, rate, start, bin)?,
            projection(b, rate, start, bin)?,
            projection(c, rate, start, bin)?,
        ];
        if x.input_hz != y.input_hz
            || x.input_hz != z.input_hz
            || x.folds.len() != y.folds.len()
            || x.folds.len() != z.folds.len()
        {
            return None;
        }
        for (p, (q, r)) in x.folds.iter().zip(y.folds.iter().zip(&z.folds)) {
            if p.output_hz != q.output_hz || p.output_hz != r.output_hz || p.order != q.order || p.order != r.order {
                return None;
            }
            if settled([p.relative_db, q.relative_db, r.relative_db]) {
                count += 1
            }
        }
    }
    Some(count)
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
    let p = kind.prepare(rate, main.source().len().try_into().ok()?, peak).ok()?;
    use imd::ImdStimulus::*;
    for (x, stim) in takes.iter().zip([BothCarriers, LowerOnly, UpperOnly, BothCarriers]) {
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
    let candidates = analyze_imd(&double(main.source()), &double(&main.post), rate as f64, bins, basis).ok()?;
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
    let [direct, main, oversampled] = takes else { return None };
    if c.direct != Some(direct.id()) || c.oversampled != Some(oversampled.id()) {
        return None;
    }
    let plan =
        alias::FoldStimulusPlan::prepare(rate, main.source().len().try_into().ok()?, bin, order, peak, ceiling).ok()?;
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
        for (check, qualified) in [(&before, entry.without_oversampling), (&after, entry.with_oversampling)] {
            let source = check.folds.iter().find(|p| p.order == entry.order as usize)?;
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
