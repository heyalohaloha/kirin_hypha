//! U23: projected fold locations for settled high-frequency sine steps.
//! A measured line at a predicted bin is a candidate, not proof of its origin.
use super::harmonics::{InvalidCapture, Level};
use super::intermodulation::{coherent_peak_spectrum, supported_capture};

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Fold {
    pub order: usize,
    pub output_hz: f64,
    pub relative_db: Level,
}

#[derive(Debug, Clone, PartialEq)]
pub struct AliasMapPoint {
    pub input_hz: f64,
    pub folds: Vec<Fold>,
    /// Unique, unambiguous folded bins only; no claim that all energy is aliasing.
    pub candidate_total_db: Level,
}

fn db_ratio(amplitude: f64, reference: f64) -> Level {
    if amplitude <= reference * 1e-15 {
        Level::BelowFloor
    } else {
        Level::ObservedDb(20.0 * (amplitude / reference).log10())
    }
}

pub fn analyze_folded_tone(
    pre: &[f64],
    post: &[f64],
    fs: f64,
    bin: usize,
    max_order: usize,
) -> Result<AliasMapPoint, InvalidCapture> {
    analyze_fold(pre, post, fs, bin, max_order, false)
}

/// Design §239–240. The legacy diagnostic above is root-sum-square.
/// This product path uses the sum of amplitudes, on identical usable
/// bins on both sides, normalized to the respective carrier, minus PRE.
pub fn analyze_folds_above_pre(
    pre: &[f64],
    post: &[f64],
    fs: f64,
    bin: usize,
    max_order: usize,
) -> Result<AliasMapPoint, InvalidCapture> {
    analyze_fold(pre, post, fs, bin, max_order, true)
}

fn analyze_fold(
    pre: &[f64],
    post: &[f64],
    fs: f64,
    bin: usize,
    max_order: usize,
    remove_input: bool,
) -> Result<AliasMapPoint, InvalidCapture> {
    let n = pre.len();
    if n != post.len()
        || !supported_capture(pre)
        || !supported_capture(post)
        || !(2..=64).contains(&max_order)
    {
        return Err(InvalidCapture::Shape);
    }
    if !(8_000.0..=384_000.0).contains(&fs) {
        return Err(InvalidCapture::SampleRate);
    }
    if bin == 0 || bin >= n.div_ceil(2) {
        return Err(InvalidCapture::FundamentalOutsideBand);
    }
    let input = coherent_peak_spectrum(pre);
    let output = coherent_peak_spectrum(post);
    let other: f64 = input
        .iter()
        .enumerate()
        .filter(|(k, _)| *k != bin)
        .map(|(_, a)| a * a)
        .sum();
    if input[bin] <= 1e-15 || other > input[bin].powi(2) * 1e-8 {
        return Err(InvalidCapture::IncoherentPre);
    }
    if output[bin] <= 1e-15 {
        return Err(InvalidCapture::MissingPostFundamental);
    }
    let folded_bin = |q: usize| {
        let a = q % n;
        a.min(n - a)
    };
    let mut occupied = vec![0u8; n / 2 + 1];
    for h in 1..=max_order {
        occupied[folded_bin(h * bin)] += 1;
    }
    let mut powers = 0.0;
    let (mut sent, mut returned) = (0., 0.);
    let above = |y: f64, x: f64| db_ratio(y / output[bin] - x / input[bin], 1.);

    let mut usable = 0;
    let mut folds = Vec::new();
    for h in 2..=max_order {
        let unfolded = h * bin;
        if 2 * unfolded <= n {
            continue;
        }
        let k = folded_bin(unfolded);
        let relative_db = if k == 0 || 2 * k == n || occupied[k] != 1 {
            Level::OutOfRange
        } else {
            usable += 1;
            powers += output[k].powi(2);
            if remove_input {
                sent += input[k];
                returned += output[k];
                above(output[k], input[k])
            } else {
                db_ratio(output[k], output[bin])
            }
        };
        folds.push(Fold {
            order: h,
            output_hz: k as f64 * fs / n as f64,
            relative_db,
        });
    }
    Ok(AliasMapPoint {
        input_hz: bin as f64 * fs / n as f64,
        folds,
        candidate_total_db: if usable == 0 {
            Level::OutOfRange
        } else if remove_input {
            above(returned, sent)
        } else {
            db_ratio(powers.sqrt(), output[bin])
        },
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::f64::consts::TAU;

    #[test]
    fn hard_clip_folds_and_oversampled_bandlimited_clip_does_not() {
        const N: usize = 4096;
        const K: usize = 731;
        let phase = |i: usize, n: usize| TAU * K as f64 * i as f64 / n as f64;
        let pre: Vec<_> = (0..N).map(|i| phase(i, N).sin()).collect();
        let clip = |x: f64| x.clamp(-0.4, 0.4);
        let direct: Vec<_> = pre.iter().copied().map(clip).collect();
        let n8 = 8 * N;
        // Project oversampled clip onto the harmonics below the original
        // Nyquist before downsampling. Odd symmetry leaves only the carrier.
        let a = 2.0 / n8 as f64
            * (0..n8)
                .map(|i| {
                    let s = phase(i, n8).sin();
                    s * clip(s)
                })
                .sum::<f64>();
        let bandlimited: Vec<_> = pre.iter().map(|x| a * x).collect();
        let m = analyze_folded_tone(&pre, &direct, 48_000.0, K, 11).unwrap();
        let clean = analyze_folded_tone(&pre, &bandlimited, 48_000.0, K, 11).unwrap();
        let third = m.folds.iter().find(|h| h.order == 3).unwrap();
        assert_eq!(third.output_hz, (N - 3 * K) as f64 * 48_000.0 / N as f64);
        assert!(matches!(third.relative_db,Level::ObservedDb(db) if db > -25.0));
        assert!(matches!(
            clean.folds[0].relative_db,
            Level::BelowFloor | Level::ObservedDb(..)
        ));
        assert!(!matches!(clean.candidate_total_db,Level::ObservedDb(db) if db > -120.0));
    }
    #[test]
    fn folds_on_a_carrier_are_not_reported_as_measured() {
        let pre: Vec<_> = (0..4096).map(|i| (TAU * i as f64 / 4.0).sin()).collect();
        let m = analyze_folded_tone(&pre, &pre, 48_000.0, 1024, 5).unwrap();
        assert_eq!(m.folds[0].order, 3);
        assert_eq!(m.folds[0].relative_db, Level::OutOfRange);
        assert_eq!(m.candidate_total_db, Level::OutOfRange);
    }
}
