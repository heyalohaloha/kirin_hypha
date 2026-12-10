//! U21: coherent rectangular FFT. All power values are mean-square (FS²).
use rustfft::{num_complex::Complex, FftPlanner};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum InvalidCapture {
    Shape,
    SampleRate,
    FundamentalOutsideBand,
    NonFinite,
    IncoherentPre,
    MissingPostFundamental,
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub enum Level {
    /// A numeric observation, not a repeatability verdict.
    ObservedDb(f64),
    BelowFloor,
    OutOfRange,
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub enum Repeatability {
    NotMeasured,
    BelowFloor,
    OutOfRange,
    Measured { db: f64, spread_db: f64 },
    Varying { min_db: f64, max_db: f64 },
}

/// A verdict needs three numeric observations of the *same* recipe and basis.
pub fn repeatability(levels: [Option<Level>; 3]) -> Repeatability {
    if levels.iter().any(Option::is_none) {
        return Repeatability::NotMeasured;
    }
    let mut values = [0.0; 3];
    for (value, level) in values.iter_mut().zip(levels) {
        match level {
            Some(Level::ObservedDb(db)) if db.is_finite() => *value = db,
            Some(Level::BelowFloor) => return Repeatability::BelowFloor,
            Some(Level::OutOfRange) => return Repeatability::OutOfRange,
            _ => return Repeatability::NotMeasured,
        }
    }
    values.sort_by(f64::total_cmp);
    let spread_db = values[2] - values[0];
    if spread_db <= 0.05 {
        Repeatability::Measured {
            db: values[1],
            spread_db,
        }
    } else {
        Repeatability::Varying {
            min_db: values[0],
            max_db: values[2],
        }
    }
}

#[derive(Debug, Clone, PartialEq)]
pub struct Harmonic {
    pub order: usize,
    pub hz: f64,
    pub post_dbc: Level,
}

#[derive(Debug, Clone, PartialEq)]
pub struct Harmonics {
    pub fundamental_hz: f64,
    /// RMS dBFS: full-scale peak sine is approximately −3.01 dBFS.
    pub pre_fundamental_dbfs: f64,
    pub post_fundamental_dbfs: f64,
    pub harmonics: Vec<Harmonic>,
    pub thd_db: Level,
    pub thdn_db: Level,
    /// Separate silent-input POST capture, not the residual of the tone.
    pub noise_floor_dbfs: Option<Level>,
    pub band_low_hz: f64,
    pub band_high_hz: f64,
}

// Prevent spurious finite dB from roundoff. This is a numerical, not a hardware, floor.
const MIN_RATIO_POWER: f64 = 1e-30;

fn level(power: f64, reference: f64, silence_power: Option<f64>, numerical_ratio: f64) -> Level {
    if power <= reference * numerical_ratio
        || silence_power.is_some_and(|floor| power <= 100.0 * floor)
    {
        Level::BelowFloor
    } else {
        Level::ObservedDb(10.0 * (power / reference).log10())
    }
}

/// PRE and POST must be the steady-state section of the same sine step.
/// The recipe supplies the integer FFT bin; no peak hopping or alignment is done.
/// The optional quiet POST trace has the same length/rate, with silent PRE.
pub fn analyze_coherent_tone(
    pre: &[f64],
    post: &[f64],
    silent_post: Option<&[f64]>,
    sample_rate_hz: f64,
    fundamental_bin: usize,
) -> Result<Harmonics, InvalidCapture> {
    let n = pre.len();
    if !(32..=1_048_576).contains(&n)
        || post.len() != n
        || silent_post.is_some_and(|s| s.len() != n)
    {
        return Err(InvalidCapture::Shape);
    }
    if !sample_rate_hz.is_finite() || !(8_000.0..=384_000.0).contains(&sample_rate_hz) {
        return Err(InvalidCapture::SampleRate);
    }
    if pre
        .iter()
        .chain(post)
        .chain(silent_post.into_iter().flatten())
        .any(|s| !s.is_finite() || s.abs() > 1.0e12)
    {
        return Err(InvalidCapture::NonFinite);
    }
    let bin_hz = sample_rate_hz / n as f64;
    let low_bin = (20.0 / bin_hz).ceil() as usize;
    let high_bin = ((20_000.0 / bin_hz).floor() as usize).min(n / 2);
    if !(low_bin..=high_bin).contains(&fundamental_bin) || fundamental_bin >= n.div_ceil(2) {
        return Err(InvalidCapture::FundamentalOutsideBand);
    }

    let fft = FftPlanner::<f64>::new().plan_fft_forward(n);
    let spectrum = |signal: &[f64]| -> Vec<f64> {
        let mut bins: Vec<_> = signal.iter().map(|&s| Complex::new(s, 0.0)).collect();
        fft.process(&mut bins);
        bins[..=n / 2]
            .iter()
            .enumerate()
            .map(|(k, c)| {
                let factor = if k == 0 || 2 * k == n { 1.0 } else { 2.0 };
                factor * (c.norm() / n as f64).powi(2)
            })
            .collect()
    };
    let pre_spec = spectrum(pre);
    let pre_power = pre_spec[fundamental_bin];
    // Reject noncoherent, windowed, clipped or wrong-frequency excitation.
    // Allow −80 dB of contamination relative to the commanded sine.
    let pre_other: f64 = pre_spec
        .iter()
        .enumerate()
        .filter(|(k, _)| *k != fundamental_bin)
        .map(|(_, &p)| p)
        .sum();
    if pre_power <= MIN_RATIO_POWER || pre_other > pre_power * 1.0e-8 {
        return Err(InvalidCapture::IncoherentPre);
    }
    let post_spec = spectrum(post);
    let floor_spec = silent_post.map(spectrum);
    let post_power = post_spec[fundamental_bin];
    if post_power <= MIN_RATIO_POWER
        || floor_spec
            .as_ref()
            .is_some_and(|floor| post_power <= 100.0 * floor[fundamental_bin])
    {
        return Err(InvalidCapture::MissingPostFundamental);
    }
    // The coherent sine, phase generation and FFT are all finite precision.
    // A near-empty band can accumulate leakage power across bins. Bound that
    // numerical contribution by one epsilon-squared power unit per frame,
    // relative to the carrier; the measured quiet-band floor stays separate.
    let numerical_ratio = MIN_RATIO_POWER.max(n as f64 * f64::EPSILON.powi(2));
    let mut harmonics = Vec::new();
    let (mut thd_power, mut thd_floor) = (0.0, 0.0);
    for k in (2 * fundamental_bin..=n / 2).step_by(fundamental_bin) {
        let floor = floor_spec.as_ref().map(|f| f[k]);
        harmonics.push(Harmonic {
            order: k / fundamental_bin,
            hz: k as f64 * bin_hz,
            post_dbc: level(post_spec[k], post_power, floor, numerical_ratio),
        });
        if k <= high_bin {
            thd_power += post_spec[k];
            thd_floor += floor.unwrap_or(0.0);
        }
    }
    // Sum the other bins directly: subtracting the fundamental from total
    // power would lose very low residuals through cancellation.
    let residual: f64 = (low_bin..=high_bin)
        .filter(|&k| k != fundamental_bin)
        .map(|k| post_spec[k])
        .sum();
    let residual_floor = floor_spec.as_ref().map(|f| {
        (low_bin..=high_bin)
            .filter(|&k| k != fundamental_bin)
            .map(|k| f[k])
            .sum()
    });
    Ok(Harmonics {
        fundamental_hz: fundamental_bin as f64 * bin_hz,
        pre_fundamental_dbfs: 10.0 * pre_power.log10(),
        post_fundamental_dbfs: 10.0 * post_power.log10(),
        harmonics,
        thd_db: if 2 * fundamental_bin > high_bin {
            Level::OutOfRange
        } else {
            level(
                thd_power,
                post_power,
                floor_spec.as_ref().map(|_| thd_floor),
                numerical_ratio,
            )
        },
        thdn_db: level(
            residual,
            post_power + residual,
            residual_floor,
            numerical_ratio,
        ),
        noise_floor_dbfs: floor_spec.as_ref().map(|f| {
            level(
                f[low_bin..=high_bin].iter().sum(),
                1.0,
                None,
                MIN_RATIO_POWER,
            )
        }),
        band_low_hz: 20.0,
        band_high_hz: 20_000.0_f64.min(sample_rate_hz / 2.0),
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::f64::consts::TAU;
    const N: usize = 4096;
    const FS: f64 = 48_000.0;
    const K: usize = 85;
    fn tone(k: f64, peak: f64) -> Vec<f64> {
        (0..N)
            .map(|i| peak * (TAU * k * i as f64 / N as f64).sin())
            .collect()
    }
    fn db(gain: f64) -> f64 {
        20.0 * gain.abs().log10()
    }
    fn near(level: Level, expected_db: f64, tolerance: f64) {
        let Level::ObservedDb(actual) = level else {
            panic!("missing {expected_db}: {level:?}")
        };
        assert!(
            (actual - expected_db).abs() <= tolerance,
            "{actual} != {expected_db}"
        );
    }
    #[test]
    fn polynomial_matches_known_harmonics_and_both_denominators() {
        let pre = tone(K as f64, 0.5);
        let post: Vec<_> = pre
            .iter()
            .map(|&x| x + 0.08 * x * x + 0.02 * x * x * x)
            .collect();
        let h1: f64 = 0.5 + 0.02 * 0.125 * 0.75;
        let h2: f64 = 0.08 * 0.25 * 0.5;
        let h3: f64 = 0.02 * 0.125 * 0.25;
        let m = analyze_coherent_tone(&pre, &post, None, FS, K).unwrap();
        near(m.harmonics[0].post_dbc, db(h2 / h1), 0.1);
        near(m.harmonics[1].post_dbc, db(h3 / h1), 0.1);
        near(m.thd_db, db(h2.hypot(h3) / h1), 0.1);
        near(m.thdn_db, db(h2.hypot(h3) / h1.hypot(h2.hypot(h3))), 0.1);
    }
    #[test]
    fn loopback_is_below_140_db_and_rejects_noncoherent_pre() {
        let pre = tone(K as f64, 0.5);
        let m = analyze_coherent_tone(&pre, &pre, None, FS, K).unwrap();
        for l in [m.thd_db, m.thdn_db] {
            assert!(
                matches!(l, Level::BelowFloor) || matches!(l, Level::ObservedDb(v) if v < -140.0)
            );
        }
        let off_bin = tone(K as f64 + 0.25, 0.5);
        assert_eq!(
            analyze_coherent_tone(&off_bin, &pre, None, FS, K),
            Err(InvalidCapture::IncoherentPre)
        );
    }
    #[test]
    fn separate_quiet_capture_and_residual_use_rms_and_band() {
        let pre = tone(K as f64, 0.5);
        let quiet = tone(123.0, 1e-5);
        let noise = tone(123.0, 1e-3);
        let ultrasonic = tone(1800.0, 0.1);
        let post: Vec<_> = pre
            .iter()
            .zip(noise)
            .zip(ultrasonic)
            .map(|((&x, b), u)| x + b + u + 0.4)
            .collect();
        let m = analyze_coherent_tone(&pre, &post, Some(&quiet), FS, K).unwrap();
        assert_eq!(m.thd_db, Level::BelowFloor);
        near(m.thdn_db, db(0.001 / 0.5_f64.hypot(0.001)), 0.001);
        near(m.noise_floor_dbfs.unwrap(), db(1e-5 / 2_f64.sqrt()), 0.001);
    }
    #[test]
    fn weak_coherent_harmonic_is_numeric_above_the_roundoff_bound() {
        let pre = tone(K as f64, 0.5);
        let harmonic = tone((2 * K) as f64, 0.5e-10);
        let post: Vec<_> = pre.iter().zip(harmonic).map(|(&a, b)| a + b).collect();
        let m = analyze_coherent_tone(&pre, &post, None, FS, K).unwrap();
        near(m.harmonics[0].post_dbc, -200.0, 0.1);
        near(m.thd_db, -200.0, 0.1);
        near(m.thdn_db, -200.0, 0.1);
    }

    #[test]
    fn known_harmonic_and_in_band_residual_are_not_conflated() {
        use std::f64::consts::{FRAC_1_SQRT_2, PI};
        let pre = tone(K as f64, 0.5);
        let harmonic = tone((3 * K) as f64, 0.0005);
        // Four mutually orthogonal, in-band non-harmonic components with
        // total RMS 0.002 times the fundamental RMS.
        let mut post = pre.clone();
        for (i, (out, &h)) in post.iter_mut().zip(&harmonic).enumerate() {
            *out += h;
            for k in [123, 191, 237, 401] {
                *out += 0.0005 * (2.0 * PI * k as f64 * i as f64 / N as f64).cos();
            }
        }
        let m = analyze_coherent_tone(&pre, &post, None, FS, K).unwrap();
        near(m.thd_db, -60.0, 0.001);
        let residual_power = (0.0005 * FRAC_1_SQRT_2).powi(2) * 5.0;
        let total_power = (0.5 * FRAC_1_SQRT_2).powi(2) + residual_power;
        near(
            m.thdn_db,
            10.0 * (residual_power / total_power).log10(),
            0.001,
        );
    }
    #[test]
    fn thd_without_in_band_harmonics_is_out_of_range() {
        let k = 1000;
        let pre = tone(k as f64, 0.5);
        let m = analyze_coherent_tone(&pre, &pre, None, FS, k).unwrap();
        assert_eq!(m.thd_db, Level::OutOfRange);
        assert_eq!(m.harmonics[0].order, 2);
        assert!(m.harmonics[0].hz > m.band_high_hz);
    }
    #[test]
    fn only_three_agreeing_observations_are_measured() {
        let a = Some(Level::ObservedDb(-42.0));
        assert!(matches!(
            repeatability([a, a, a]),
            Repeatability::Measured { spread_db: 0.0, .. }
        ));
        assert_eq!(repeatability([a, a, None]), Repeatability::NotMeasured);
        assert!(matches!(
            repeatability([a, a, Some(Level::ObservedDb(-41.0))]),
            Repeatability::Varying { .. }
        ));
    }
}
