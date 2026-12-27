// Worker-local presentation of the settled distortion proof.
use super::{Harmonics, Level, ResultPoint};
pub(super) fn apply(
    out: &mut ResultPoint,
    [a, b, c]: [&Harmonics; 3],
    values: [Option<Level>; 3],
    noise: bool,
) -> Option<()> {
    // Settled last-window values need the independent local proof; no full-take fallback.
    if out.qualifier == 1 {
        use kirin_measure::measure_offline::harmonic_temporal::{
            evidence_verdict, short_moved, TemporalVerdict,
        };
        let vote = if noise {
            use kirin_measure::measure_offline::distortion_settlement::{series, Nine};
            match [a, b, c].map(|x| x.thdn_windows.as_ref()) {
                [Some((av, asig, h)), Some((bv, bsig, hb)), Some((cv, csig, hc))]
                    if h == hb && h == hc =>
                {
                    match series([av, bv, cv], [asig, bsig, csig], *h) {
                        // The short-window guard also covers THD+N.
                        Nine::Single { .. }
                            if [a, b, c]
                                .iter()
                                .any(|x| x.temporal.as_ref().is_none_or(short_moved)) =>
                        {
                            TemporalVerdict::Moved
                        }
                        Nine::Single { .. } => TemporalVerdict::SingleAllowed,
                        Nine::RepeatRange { low, high } => TemporalVerdict::Varying { low, high },
                        Nine::NoiseRange { low, high } => TemporalVerdict::NoiseRange { low, high },
                        Nine::NotMeasured => TemporalVerdict::Insufficient,
                        Nine::NotSettled => TemporalVerdict::NotSettled,
                    }
                }
                _ => TemporalVerdict::Insufficient,
            }
        } else {
            match [a, b, c].map(|v| v.temporal.clone()) {
                [Some(a), Some(b), Some(c)] => evidence_verdict([a, b, c]),
                _ => TemporalVerdict::Insufficient,
            }
        };
        let observed = || {
            let mut lo = f64::INFINITY;
            let mut hi = f64::NEG_INFINITY;
            for q in [a, b, c] {
                if noise {
                    for &v in &q.thdn_windows.as_ref()?.0 {
                        lo = lo.min(v);
                        hi = hi.max(v);
                    }
                } else {
                    for v in &q.temporal.as_ref()?.local {
                        let d = v.thd_db?;
                        lo = lo.min(d);
                        hi = hi.max(d);
                    }
                }
            }
            kirin_measure::measure_offline::distortion_settlement::outward(lo, hi)
        };
        match vote {
            TemporalVerdict::SingleAllowed => {
                let [Some(Level::ObservedDb(x)), Some(Level::ObservedDb(y)), Some(Level::ObservedDb(z))] =
                    values
                else {
                    return None;
                };
                out.value =
                    kirin_measure::measure_offline::distortion_settlement::power_mean_db([
                        x, y, z,
                    ])?;
            }
            TemporalVerdict::Varying { low, high } => {
                [out.low, out.high] =
                    kirin_measure::measure_offline::distortion_settlement::outward(low, high)?;
                out.value = 0.;
                out.qualifier = 2;
            }
            // THD+N is a different physical aggregate; never fake its
            // range from a local THD-only estimate.
            TemporalVerdict::Moved => out.qualifier = 6,
            TemporalVerdict::NoiseRange { low, high } => {
                out.qualifier = 9;
                [out.low, out.high] =
                    kirin_measure::measure_offline::distortion_settlement::outward(low, high)?;
                out.value = 0.;
            }
            TemporalVerdict::TooShort => out.qualifier = 7,
            TemporalVerdict::NotSettled => {
                if let Some(range) = observed() {
                    [out.low, out.high] = range;
                    out.qualifier = 5;
                    out.value = 0.;
                } else {
                    out.qualifier = 8;
                }
            }
            TemporalVerdict::Insufficient => out.qualifier = 8,
        }
        if matches!(out.qualifier, 5 | 9) {
            return Some(());
        }
        if out.qualifier >= 5 {
            out.value = 0.;
            out.low = 0.;
            out.high = 0.;
            return Some(());
        }
    }
    Some(())
}
