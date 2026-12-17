//! U22: two-tone IMD and normalized harmonic response at requested sweep points.
use super::harmonics::{analyze_coherent_tone, Harmonics, InvalidCapture, Level};
use rustfft::{num_complex::Complex, FftPlanner};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ImdRecipe {
    /// Four sidebands around the upper carrier. Reference: upper carrier.
    Smpte,
    /// f2-f1, 2*f1-f2 and 2*f2-f1. Reference: sum of both carriers.
    Difference,
}
#[derive(Debug, Clone, PartialEq)]
pub struct ImdComponent {
    pub hz: f64,
    pub relative_db: Level,
}
#[derive(Debug, Clone, PartialEq)]
pub struct Imd {
    pub components: Vec<ImdComponent>,
    /// Sum of component amplitudes divided by the stated reference amplitude.
    pub total_db: Level,
}

fn db_ratio(amplitude: f64, reference: f64) -> Level {
    if amplitude <= reference * 1.0e-15 {
        Level::BelowFloor
    } else {
        Level::ObservedDb(20.0 * (amplitude / reference).log10())
    }
}

pub(super) fn supported_capture(s: &[f64]) -> bool {
    (32..=1_048_576).contains(&s.len()) && s.iter().all(|x| x.is_finite() && x.abs() <= 1.0e12)
}

pub(super) fn coherent_peak_spectrum(s: &[f64]) -> Vec<f64> {
    let n = s.len();
    let mut bins: Vec<_> = s.iter().map(|x| Complex::new(*x, 0.0)).collect();
    FftPlanner::<f64>::new()
        .plan_fft_forward(n)
        .process(&mut bins);
    bins[..=n / 2]
        .iter()
        .enumerate()
        .map(|(k, c)| {
            let factor = if k == 0 || 2 * k == n { 1.0 } else { 2.0 };
            factor * c.norm() / n as f64
        })
        .collect()
}

/// The two coherent bins are explicit and carriers must both be in PRE and POST.
/// Reject configurations where an IMD product overlaps another product or carrier.
pub fn analyze_imd(
    pre: &[f64],
    post: &[f64],
    sample_rate_hz: f64,
    bins: [usize; 2],
    recipe: ImdRecipe,
) -> Result<Imd, InvalidCapture> {
    analyze_pair(pre, post, sample_rate_hz, bins, recipe, false)
}

/// Product mode: compare normalized AMPLITUDE sums in a single trial.
/// Subtract PRE in the linear domain before converting to dBc. Do not
/// subtract dB, silently reuse the POST carrier, or claim a zero residual.
pub fn analyze_imd_above_pre(
    pre: &[f64],
    post: &[f64],
    sample_rate_hz: f64,
    bins: [usize; 2],
    recipe: ImdRecipe,
) -> Result<Imd, InvalidCapture> {
    analyze_pair(pre, post, sample_rate_hz, bins, recipe, true)
}

fn analyze_pair(
    pre: &[f64],
    post: &[f64],
    sample_rate_hz: f64,
    bins: [usize; 2],
    recipe: ImdRecipe,
    remove_input: bool,
) -> Result<Imd, InvalidCapture> {
    let n = pre.len();
    if n != post.len() || !supported_capture(pre) || !supported_capture(post) {
        return Err(InvalidCapture::Shape);
    }
    if !(8_000.0..=384_000.0).contains(&sample_rate_hz) {
        return Err(InvalidCapture::SampleRate);
    }
    let [lo, hi] = bins;
    if lo == 0 || lo >= hi || hi >= n.div_ceil(2) {
        return Err(InvalidCapture::FundamentalOutsideBand);
    }
    let positive = |x: Option<usize>| x.filter(|&k| k > 0 && k < n.div_ceil(2));
    let expected = match recipe {
        ImdRecipe::Smpte => vec![
            hi.checked_sub(2 * lo),
            hi.checked_sub(lo),
            Some(hi + lo),
            Some(hi + 2 * lo),
        ],
        ImdRecipe::Difference => vec![Some(hi - lo), (2 * lo).checked_sub(hi), Some(2 * hi - lo)],
    };
    let mut products = Vec::new();
    for k in expected {
        let k = positive(k).ok_or(InvalidCapture::FundamentalOutsideBand)?;
        if bins.contains(&k) || products.contains(&k) {
            return Err(InvalidCapture::FundamentalOutsideBand);
        }
        products.push(k);
    }
    let input = coherent_peak_spectrum(pre);
    let in_power = input[lo].powi(2) + input[hi].powi(2);
    let other: f64 = input
        .iter()
        .enumerate()
        .filter(|(k, _)| !bins.contains(k))
        .map(|(_, a)| a * a)
        .sum();
    if input[lo].min(input[hi]) <= 1e-15 || other > in_power * 1e-8 {
        return Err(InvalidCapture::IncoherentPre);
    }
    let output = coherent_peak_spectrum(post);
    if output[lo].min(output[hi]) <= 1e-15 {
        return Err(InvalidCapture::MissingPostFundamental);
    }
    let reference = match recipe {
        ImdRecipe::Smpte => output[hi],
        ImdRecipe::Difference => output[lo] + output[hi],
    };
    let sent = match recipe {
        ImdRecipe::Smpte => input[hi],
        ImdRecipe::Difference => input[lo] + input[hi],
    };
    let above = |observed: f64, floor: f64| {
        if remove_input {
            db_ratio(observed / reference - floor / sent, 1.)
        } else {
            db_ratio(observed, reference)
        }
    };
    let sum = |x: &[f64]| products.iter().map(|&k| x[k]).sum::<f64>();
    Ok(Imd {
        total_db: above(sum(&output), sum(&input)),
        components: products
            .into_iter()
            .map(|k| ImdComponent {
                hz: k as f64 * sample_rate_hz / n as f64,
                relative_db: above(output[k], input[k]),
            })
            .collect(),
    })
}

/// Harmonic-vs-frequency data from coherent, settled dwells; no interpolation.
/// Each point carries its own errors so one unusable recording doesn't erase the rest.
pub fn analyze_harmonic_dwells<'a>(
    points: impl IntoIterator<Item = (usize, &'a [f64], &'a [f64])>,
    sample_rate_hz: f64,
) -> Vec<Result<Harmonics, InvalidCapture>> {
    points
        .into_iter()
        .map(|(k, pre, post)| analyze_coherent_tone(pre, post, None, sample_rate_hz, k))
        .collect()
}

/// An impulse-response section already separated by the calibrated log-sweep
/// inverse. The upstream calibration converts each section to output per unit input.
pub struct SweepOrder<'a> {
    pub order: usize,
    pub impulse: &'a [f64],
    pub scale: f64,
}

/// Read Hk(f) from separated, calibrated responses. The k-th response is sampled
/// at its **output** frequency k*f, not at f. No values at or above Nyquist.
/// Values near the missing fundamental do not imply a zero-distortion result.
pub fn sweep_harmonics_at(
    fundamental: SweepOrder<'_>,
    higher: &[SweepOrder<'_>],
    hz: f64,
    fs: f64,
) -> Result<Vec<(usize, Level)>, InvalidCapture> {
    if !(8_000.0..=384_000.0).contains(&fs) || !(0.0..fs / 2.0).contains(&hz) || hz == 0.0 {
        return Err(InvalidCapture::SampleRate);
    }
    let at = |s: &SweepOrder<'_>, hz: f64| -> Result<f64, InvalidCapture> {
        if !supported_capture(s.impulse) || !(0.0..=1e12).contains(&s.scale) || s.scale == 0.0 {
            return Err(InvalidCapture::Shape);
        }
        let step = -std::f64::consts::TAU * hz / fs;
        let z = s
            .impulse
            .iter()
            .enumerate()
            .fold(Complex::new(0.0, 0.0), |sum, (i, &x)| {
                sum + Complex::from_polar(x, step * i as f64)
            });
        Ok(z.norm() * s.scale)
    };
    if fundamental.order != 1 || higher.iter().any(|s| s.order < 2) {
        return Err(InvalidCapture::Shape);
    }
    let carrier = at(&fundamental, hz)?;
    if carrier <= 1e-15 {
        return Err(InvalidCapture::MissingPostFundamental);
    }
    higher
        .iter()
        .map(|s| {
            let output_hz = hz * s.order as f64;
            let result = if output_hz >= fs / 2.0 {
                Level::OutOfRange
            } else {
                db_ratio(at(s, output_hz)?, carrier)
            };
            Ok((s.order, result))
        })
        .collect()
}

#[cfg(test)]
mod tests {
    use super::*;
    const N: usize = 4096;
    fn sine(k: usize, i: usize) -> f64 {
        (std::f64::consts::TAU * k as f64 * i as f64 / N as f64).sin()
    }
    fn near(v: Level, expected: f64) {
        assert!(
            matches!(v, Level::ObservedDb(db) if (db-expected).abs() < 0.1),
            "{v:?}, expected {expected}"
        );
    }
    #[test]
    fn polynomial_difference_product_and_sum_carrier_reference() {
        let (lo, hi) = (1600, 1700);
        let (a, b, q): (f64, f64, f64) = (0.3, 0.2, 0.06);
        let pre: Vec<_> = (0..N).map(|i| a * sine(lo, i) + b * sine(hi, i)).collect();
        let post: Vec<_> = pre.iter().map(|&x| x + q * x * x).collect();
        let m = analyze_imd(&pre, &post, 48_000.0, [lo, hi], ImdRecipe::Difference).unwrap();
        let expected = 20.0 * (q * a * b / (a + b)).log10();
        near(m.components[0].relative_db, expected);
        near(m.total_db, expected);
    }
    #[test]
    fn smpte_cubic_sidebands_and_overlap_rejection() {
        let (lo, hi) = (5, 597);
        let (a, b, c): (f64, f64, f64) = (0.4, 0.1, 0.2);
        let pre: Vec<_> = (0..N).map(|i| a * sine(lo, i) + b * sine(hi, i)).collect();
        let post: Vec<_> = pre.iter().map(|&x| x + c * x * x * x).collect();
        let m = analyze_imd(&pre, &post, 48_000.0, [lo, hi], ImdRecipe::Smpte).unwrap();
        let expected =
            20.0 * ((1.5 * c * a * a * b) / (b + c * (1.5 * a * a * b + 0.75 * b * b * b))).log10();
        near(m.total_db, expected);
        assert!(analyze_imd(&pre, &post, 48_000.0, [5, 10], ImdRecipe::Smpte).is_err());
    }
    #[test]
    fn reads_separated_second_order_at_its_output_frequency() {
        let mut h1 = [0.0; 64];
        let mut h2 = [0.0; 64];
        h1[0] = 1.0;
        h2[0] = 0.1;
        h2[12] = 0.1;
        let higher = [SweepOrder {
            order: 2,
            impulse: &h2,
            scale: 1.0,
        }];
        let got = sweep_harmonics_at(
            SweepOrder {
                order: 1,
                impulse: &h1,
                scale: 1.0,
            },
            &higher,
            2_000.0,
            48_000.0,
        )
        .unwrap();
        near(got[0].1, 20.0 * 0.2_f64.log10());
        let got = sweep_harmonics_at(
            SweepOrder {
                order: 1,
                impulse: &h1,
                scale: 1.0,
            },
            &higher,
            12_000.0,
            48_000.0,
        )
        .unwrap();
        assert_eq!(got[0].1, Level::OutOfRange);
    }
}
