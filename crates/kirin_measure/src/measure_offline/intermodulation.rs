//! U22: two-tone IMD and normalized harmonic response at requested sweep points.
use super::distortion::{resolution, verdict, Line, Sum, CAPTURE_RATIO};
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
    /// The product reading of SMPTE is instead the depth of the amplitude
    /// modulation of the upper carrier at once and twice the lower frequency
    /// (root sum square); phase modulation alone is not intermodulation.
    pub total_db: Level,
    /// Upper limit, given by the product reading when nothing was found.
    pub limit_db: Option<f64>,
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

/// Product mode: a product counts only when it is clearly above what the sent
/// pair already carried there and above what the capture resolves. Otherwise
/// only an upper limit is given; amplitudes are never subtracted.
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
    let hz = |k: usize| k as f64 * sample_rate_hz / n as f64;
    if !remove_input {
        let sum: f64 = products.iter().map(|&k| output[k]).sum();
        return Ok(Imd {
            total_db: db_ratio(sum, reference),
            limit_db: None,
            components: products
                .into_iter()
                .map(|k| ImdComponent {
                    hz: hz(k),
                    relative_db: db_ratio(output[k], reference),
                })
                .collect(),
        });
    }
    let sent = match recipe {
        ImdRecipe::Smpte => input[hi],
        ImdRecipe::Difference => input[lo] + input[hi],
    };
    let mut lines: Vec<usize> = bins.iter().chain(&products).copied().collect();
    if recipe == ImdRecipe::Smpte {
        for order in 1..=24 {
            let k = order * lo;
            if k < hi && hi + k < output.len() {
                lines.push(hi - k);
                lines.push(hi + k);
            }
        }
    }
    let resolved = |k: usize| resolution(&output, sample_rate_hz / n as f64, k, &lines);
    let found: Vec<Line> = products
        .iter()
        .map(|&k| Line {
            returned: output[k] / reference,
            sent: input[k] / sent,
            floor: CAPTURE_RATIO.max(resolved(k) / reference),
        })
        .collect();
    let total = match recipe {
        ImdRecipe::Difference => verdict(&found, Sum::Amplitude),
        ImdRecipe::Smpte => {
            let (Some(returned), Some(given)) = (modulation(post, lo, hi), modulation(pre, lo, hi))
            else {
                return Ok(Imd {
                    total_db: Level::OutOfRange,
                    limit_db: None,
                    components: products
                        .iter()
                        .map(|&k| ImdComponent {
                            hz: hz(k),
                            relative_db: Level::OutOfRange,
                        })
                        .collect(),
                });
            };
            let depth: Vec<Line> = (0..2)
                .map(|m| {
                    let k = (m + 1) * lo;
                    Line {
                        returned: returned[m],
                        sent: given[m],
                        floor: CAPTURE_RATIO.max((resolved(hi - k) + resolved(hi + k)) / reference),
                    }
                })
                .collect();
            verdict(&depth, Sum::Power)
        }
    };
    Ok(Imd {
        total_db: total.level,
        limit_db: total.limit_db,
        components: products
            .into_iter()
            .zip(found)
            .map(|(k, line)| ImdComponent {
                hz: hz(k),
                relative_db: verdict(&[line], Sum::Amplitude).level,
            })
            .collect(),
    })
}

/// Depth of the amplitude modulation of the carrier at bin `hi`, at once and
/// twice the modulation bin `lo`: the envelope of the band around the carrier.
/// The band holds the sidebands up to five times `lo` (300 Hz either side).
fn modulation(signal: &[f64], lo: usize, hi: usize) -> Option<[f64; 2]> {
    let n = signal.len();
    let mut planner = FftPlanner::<f64>::new();
    let mut bins: Vec<_> = signal.iter().map(|x| Complex::new(*x, 0.0)).collect();
    planner.plan_fft_forward(n).process(&mut bins);
    let reach = (5 * lo).min(hi - 1).min(n / 2 - hi - 1);
    let mut band = vec![Complex::new(0.0, 0.0); n];
    for k in 0..=reach {
        band[k] = bins[hi + k];
        if k != 0 {
            band[n - k] = bins[hi - k];
        }
    }
    // Preserve the ordinary ±5x band. Coherent higher modulation products
    // are needed to reconstruct the magnitude of a phase-modulated carrier.
    // Only exact ±k*lo pairs are added; unrelated intervening bins remain out.
    let outer = (24 * lo).min(hi - 1).min(n / 2 - hi - 1);
    let carrier = bins[hi].norm();
    if carrier <= 0. {
        return None;
    }
    for k in (6 * lo..=outer).step_by(lo) {
        let pair = bins[hi + k].norm().hypot(bins[hi - k].norm());
        if k >= 23 * lo && pair > carrier * 0.001 {
            return None;
        }
        // Exclude exact coherent 60-Hz products from neighbouring noise.
        let mut noise: Vec<f64> = Vec::new();
        for center in [hi + k, hi - k] {
            let first = center.saturating_sub(128).max(1);
            let last = (center + 128).min(n / 2 - 1);
            for (j, bin) in bins.iter().enumerate().take(last + 1).skip(first) {
                if j.abs_diff(hi) % lo <= 2 || lo - j.abs_diff(hi) % lo <= 2 {
                    continue;
                }
                noise.push(bin.norm_sqr());
            }
        }
        let mean = if noise.is_empty() {
            0.
        } else {
            let middle = noise.len() / 2;
            *noise.select_nth_unstable_by(middle, f64::total_cmp).1 / std::f64::consts::LN_2
        };
        let floor = (3. * mean.sqrt()).max(carrier * CAPTURE_RATIO);
        if pair > floor {
            band[k] = bins[hi + k];
            band[n - k] = bins[hi - k];
        }
    }
    planner.plan_fft_inverse(n).process(&mut band);
    let mut envelope: Vec<_> = band.iter().map(|z| Complex::new(z.norm(), 0.0)).collect();
    planner.plan_fft_forward(n).process(&mut envelope);
    Some([lo, 2 * lo].map(|k| 2.0 * envelope[k].norm() / envelope[0].re))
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

#[cfg(test)]
#[path = "intermodulation_smpte_tests.rs"]
mod smpte_tests;
