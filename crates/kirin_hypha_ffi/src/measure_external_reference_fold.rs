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
