//! U21: coherent rectangular FFT. All power values are mean-square (FS²).
use super::distortion::{resolution, verdict, Line, Sum, CAPTURE_RATIO};
use crate::measure_presentation::repeats::subtraction_roundoff;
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
/// "Below the floor" is a verdict only when all three say so: one such take
/// beside two that saw something is a disagreement, not silence.
pub fn repeatability(levels: [Option<Level>; 3]) -> Repeatability {
    repeatability_within(levels, 0.05)
}

/// The same with the widest spread the three takes may have, in dB.
pub fn repeatability_within(levels: [Option<Level>; 3], most_db: f64) -> Repeatability {
    let mut values = Vec::with_capacity(3);
    let mut out_of_range = false;
    for level in levels {
        match level {
            Some(Level::ObservedDb(db)) if db.is_finite() => values.push(db),
            Some(Level::BelowFloor) => {}
            Some(Level::OutOfRange) => out_of_range = true,
            _ => return Repeatability::NotMeasured,
        }
    }
    if out_of_range {
        return Repeatability::OutOfRange;
    }
    values.sort_by(f64::total_cmp);
    let (Some(&low), Some(&high)) = (values.first(), values.last()) else {
        return Repeatability::BelowFloor;
    };
    if values.len() < 3 {
        // The range of what was seen; the other takes saw less than that.
        return Repeatability::Varying {
            min_db: low,
            max_db: high,
        };
    }
    let spread_db = high - low;
    // Exactly that far apart passes: only binary rounding is forgiven.
    if spread_db <= most_db + subtraction_roundoff(low, high, most_db) {
        Repeatability::Measured {
            db: values[1],
            spread_db,
        }
    } else {
        Repeatability::Varying {
            min_db: low,
            max_db: high,
        }
    }
}

#[derive(Debug, Clone, PartialEq)]
pub struct Harmonic {
    pub order: usize,
    pub hz: f64,
    pub post_dbc: Level,
}

/// Values, their sigmas and the hop in seconds of one series of windows.
pub type WindowSeries = (Vec<f64>, Vec<f64>, f64);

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
    /// Upper limits, given when `thd_db` / `thdn_db` is `BelowFloor`.
    pub thd_limit_db: Option<f64>,
    pub thdn_limit_db: Option<f64>,
    pub band_low_hz: f64,
    pub band_high_hz: f64,
    pub temporal: Option<super::harmonic_temporal::TemporalEvidence>,
    pub temporal_failure: u8,
    pub thdn_sigma_db: Option<f64>,
    pub thdn_windows: Option<WindowSeries>,
    pub harmonic_sigma_db: Vec<Option<f64>>,
    pub harmonic_windows: Vec<Option<WindowSeries>>,
}

// Prevent spurious finite dB from roundoff. This is a numerical, not a hardware, floor.
const MIN_RATIO_POWER: f64 = 1e-30;

fn level(power: f64, reference: f64, numerical_ratio: f64) -> Level {
    if power <= reference * numerical_ratio {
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
    // The coherent sine, phase generation and FFT are all finite precision.
    // A near-empty band can accumulate leakage power across bins. Bound that
    // numerical contribution by one epsilon-squared power unit per frame,
    // relative to the carrier; the measured quiet-band floor stays separate.
    let numerical = MIN_RATIO_POWER
        .max(pre.len() as f64 * f64::EPSILON.powi(2))
        .sqrt();
    analyze(
        pre,
        post,
        silent_post,
        sample_rate_hz,
        fundamental_bin,
        numerical,
    )
}

/// As above, for a tone that travelled as 32-bit samples: nothing smaller than
/// one rounding step of them can be called distortion.
pub fn analyze_captured_tone(
    pre: &[f64],
    post: &[f64],
    silent_post: Option<&[f64]>,
    sample_rate_hz: f64,
    fundamental_bin: usize,
) -> Result<Harmonics, InvalidCapture> {
    analyze(
        pre,
        post,
        silent_post,
        sample_rate_hz,
        fundamental_bin,
        CAPTURE_RATIO,
    )
}

fn analyze(
    pre: &[f64],
    post: &[f64],
    silent_post: Option<&[f64]>,
    sample_rate_hz: f64,
    fundamental_bin: usize,
    numerical: f64,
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
    // Each order is compared with what the sent tone already carried there.
    let amplitude: Vec<f64> = post_spec.iter().map(|p| p.sqrt()).collect();
    let orders: Vec<usize> = (2 * fundamental_bin..=n / 2)
        .step_by(fundamental_bin)
        .collect();
    let lines: Vec<usize> = std::iter::once(fundamental_bin)
        .chain(orders.iter().copied())
        .collect();
    let (carrier, sent_carrier) = (post_power.sqrt(), pre_power.sqrt());
    let mut harmonics = Vec::new();
    let mut in_band = Vec::new();
    for k in orders {
        // Ten times the amplitude of the separately measured quiet capture.
        let quiet = floor_spec.as_ref().map_or(0.0, |f| 10.0 * f[k].sqrt());
        let around = resolution(&amplitude, bin_hz, k, &lines).max(quiet);
        let line = Line {
            returned: amplitude[k] / carrier,
            sent: pre_spec[k].sqrt() / sent_carrier,
            floor: numerical.max(around / carrier),
        };
        harmonics.push(Harmonic {
            order: k / fundamental_bin,
            hz: k as f64 * bin_hz,
            post_dbc: verdict(&[line], Sum::Power).level,
        });
        if k <= high_bin {
            in_band.push(line);
        }
    }
    // Sum the other bins directly: subtracting the fundamental from total
    // power would lose very low residuals through cancellation.
    let others = |spec: &[f64]| -> f64 {
        (low_bin..=high_bin)
            .filter(|&k| k != fundamental_bin)
            .map(|k| spec[k])
            .sum()
    };
    let residual = others(&post_spec);
    let sent_residual = others(&pre_spec);
    let quiet = floor_spec
        .as_ref()
        .map_or(0.0, |f| 10.0 * (others(f) / (post_power + residual)).sqrt());
    let total = Line {
        returned: (residual / (post_power + residual)).sqrt(),
        sent: (sent_residual / (pre_power + sent_residual)).sqrt(),
        floor: numerical.max(quiet),
    };
    let thd = (2 * fundamental_bin <= high_bin).then(|| verdict(&in_band, Sum::Power));
    let thdn = verdict(&[total], Sum::Power);
    Ok(Harmonics {
        fundamental_hz: fundamental_bin as f64 * bin_hz,
        temporal: None,
        temporal_failure: 0,
        thdn_sigma_db: None,
        thdn_windows: None,
        harmonic_sigma_db: Vec::new(),
        harmonic_windows: Vec::new(),
        pre_fundamental_dbfs: 10.0 * pre_power.log10(),
        post_fundamental_dbfs: 10.0 * post_power.log10(),
        harmonics,
        thd_db: thd.map_or(Level::OutOfRange, |v| v.level),
        thd_limit_db: thd.and_then(|v| v.limit_db),
        thdn_db: thdn.level,
        thdn_limit_db: thdn.limit_db,
        noise_floor_dbfs: floor_spec
            .as_ref()
            .map(|f| level(f[low_bin..=high_bin].iter().sum(), 1.0, MIN_RATIO_POWER)),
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
    /// Audit ⑬: two takes saw about 1 % distortion, one saw none.
    #[test]
    fn one_take_below_the_floor_is_not_a_verdict_of_silence() {
        let seen = |db| Some(Level::ObservedDb(db));
        let none = Some(Level::BelowFloor);
        for levels in [
            [seen(-40.), seen(-40.01), none],
            [none, seen(-40.), seen(-40.01)],
            [seen(-40.), none, seen(-40.01)],
        ] {
            assert_eq!(
                repeatability(levels),
                Repeatability::Varying {
                    min_db: -40.01,
                    max_db: -40.
                }
            );
        }
        assert_eq!(repeatability([none; 3]), Repeatability::BelowFloor);
    }
    /// Audit ⑭: a spread of exactly 0.05 dB is inside the limit.
    #[test]
    fn exactly_the_limit_is_repeatable() {
        let seen = |db| Some(Level::ObservedDb(db));
        assert!(matches!(
            repeatability([seen(-20.), seen(-19.98), seen(-19.95)]),
            Repeatability::Measured { db, .. } if db == -19.98
        ));
        assert!(matches!(
            repeatability([seen(-20.), seen(-19.98), seen(-19.9499)]),
            Repeatability::Varying { .. }
        ));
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
