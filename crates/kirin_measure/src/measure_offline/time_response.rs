//! U24: time-domain metrics on captured or deconvolved, already aligned audio.
use super::harmonics::InvalidCapture;
use super::intermodulation::supported_capture;
use rustfft::{num_complex::Complex, FftPlanner};

#[derive(Debug, Clone, PartialEq)]
pub struct ImpulseResponse {
    pub peak_sample: f64,
    pub pre_peak_energy_fraction: f64,
    pub envelope: Vec<f64>,
    /// First sample after the peak after which the envelope remains below
    /// −60 dB. None if the observation ends too soon to tell.
    pub decay_seconds: Option<f64>,
}

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct StepResponse {
    pub overshoot_percent: f64,
    pub settling_seconds: Option<f64>,
}

fn rate(fs: f64) -> bool {
    (8_000.0..=384_000.0).contains(&fs)
}

fn tail_enter_index(trace: &[f64], hold: usize, ok: impl Fn(f64) -> bool) -> Option<usize> {
    if hold == 0 || trace.len() < hold {
        return None;
    }
    let i = trace.iter().rposition(|x| !ok(*x)).map_or(0, |i| i + 1);
    (trace.len() - i >= hold).then_some(i)
}

/// Hilbert and tail evidence require a capture with verified pre/post padding;
/// circular FFT wrap must not be mistaken for ringing.
pub fn impulse_response(
    h: &[f64],
    fs: f64,
    hold: usize,
) -> Result<ImpulseResponse, InvalidCapture> {
    if !rate(fs) {
        return Err(InvalidCapture::SampleRate);
    }
    if !supported_capture(h) || hold == 0 || hold >= h.len() {
        return Err(InvalidCapture::Shape);
    }
    let n = h.len();
    let peak = h
        .iter()
        .enumerate()
        .max_by(|(_, a), (_, b)| a.abs().total_cmp(&b.abs()))
        .unwrap()
        .0;
    if peak == 0 || peak + 1 >= n || h[peak].abs() <= 1e-15 {
        return Err(InvalidCapture::Shape);
    }
    let p = h[peak].abs();
    let l = h[peak - 1].abs();
    let r = h[peak + 1].abs();
    let d = l - 2.0 * p + r;
    let offset = if d.abs() > 1e-15 {
        (0.5 * (l - r) / d).clamp(-0.5, 0.5)
    } else {
        0.0
    };
    let power: f64 = h.iter().map(|x| x * x).sum();
    let pre_peak_energy_fraction = h[..peak].iter().map(|x| x * x).sum::<f64>() / power;

    // Pad before AND after the original trace for the offline Hilbert transform.
    let padded = (3 * n).next_power_of_two();
    let mut s = vec![Complex::new(0.0, 0.0); padded];
    for (i, x) in h.iter().enumerate() {
        s[n + i].re = *x;
    }
    let mut planner = FftPlanner::<f64>::new();
    planner.plan_fft_forward(padded).process(&mut s);
    for (k, x) in s.iter_mut().enumerate() {
        if k > 0 && k < padded / 2 {
            *x *= 2.0;
        } else if k > padded / 2 {
            *x = Complex::new(0.0, 0.0);
        }
    }
    planner.plan_fft_inverse(padded).process(&mut s);
    let envelope: Vec<_> = s[n..2 * n]
        .iter()
        .map(|x| x.norm() / padded as f64)
        .collect();
    let envelope_peak = envelope.iter().copied().fold(0.0, f64::max);
    let decay_seconds = tail_enter_index(&envelope[peak..], hold, |x| x <= 0.001 * envelope_peak)
        .map(|i| ((i as f64 - offset) / fs).max(0.0));
    Ok(ImpulseResponse {
        peak_sample: peak as f64 + offset,
        pre_peak_energy_fraction,
        envelope,
        decay_seconds,
    })
}

/// A step's percentages are ratios to its final change. That change has to
/// stand ten times clear of what either plateau does by itself (noise, the
/// drift of a fitted line, the difference between its halves) and of the
/// 24-bit step; otherwise the final value is too close to the baseline.
pub fn step_change_resolved(baseline: &[f64], settled: &[f64]) -> bool {
    let quantum = f64::powi(2.0, -23);
    match (plateau(baseline), plateau(settled)) {
        (Some((before, a)), Some((after, b))) => {
            (after - before).abs() >= 10.0 * a.max(b).max(quantum)
        }
        _ => false,
    }
}

// (mean, the largest of rms about the fitted line, drift and half difference)
fn plateau(x: &[f64]) -> Option<(f64, f64)> {
    let n = x.len();
    if n < 4 || x.iter().any(|v| !v.is_finite()) {
        return None;
    }
    let average = |x: &[f64]| x.iter().sum::<f64>() / x.len() as f64;
    let mean = average(x);
    let centre = (n - 1) as f64 / 2.0;
    let (mut xy, mut xx) = (0.0, 0.0);
    for (i, v) in x.iter().enumerate() {
        let t = i as f64 - centre;
        xy += t * (v - mean);
        xx += t * t;
    }
    let slope = xy / xx;
    let noise = (x
        .iter()
        .enumerate()
        .map(|(i, v)| (v - mean - slope * (i as f64 - centre)).powi(2))
        .sum::<f64>()
        / n as f64)
        .sqrt();
    let halves = (average(&x[n / 2..]) - average(&x[..n / 2])).abs();
    Some((mean, noise.max((slope * n as f64).abs()).max(halves)))
}

/// For a step use its output signal; for a burst use the aligned envelope of
/// its high plateau only (exclude the known release). Supply the signed measured
/// target and pre-step baseline. No tail report if the observed plateau is short.
pub fn step_or_burst_response(
    trace: &[f64],
    fs: f64,
    baseline: f64,
    target: f64,
    hold: usize,
) -> Result<StepResponse, InvalidCapture> {
    if !rate(fs) {
        return Err(InvalidCapture::SampleRate);
    }
    let change = target - baseline;
    if !supported_capture(trace)
        || [target, baseline]
            .iter()
            .any(|x| !x.is_finite() || x.abs() > 1e12)
        || change.abs() <= 1e-15
        || hold == 0
    {
        return Err(InvalidCapture::Shape);
    }
    let gain = f64::powf(10.0, 0.1 / 20.0);
    let overshoot = trace
        .iter()
        .map(|x| (x - baseline) / change - 1.0)
        .fold(0.0, f64::max);
    let index = tail_enter_index(trace, hold, |x| {
        let normalized = (x - baseline) / change;
        (1.0 / gain..=gain).contains(&normalized)
    });
    Ok(StepResponse {
        overshoot_percent: overshoot * 100.0,
        settling_seconds: index.map(|i| i as f64 / fs),
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn isolated_peak_reports_time_and_pre_ringing_energy() {
        let mut x = [0.0; 512];
        x[127] = 0.2;
        x[128] = 1.0;
        x[129] = 0.2;
        let m = impulse_response(&x, 48_000.0, 16).unwrap();
        assert!((m.peak_sample - 128.0).abs() < 0.01);
        assert!((m.pre_peak_energy_fraction - (0.04 / 1.08)).abs() < 1e-12);
        assert!((m.envelope[128] - 1.0).abs() < 1e-12);
    }
    #[test]
    fn downward_step_keeps_direction_and_late_excursion_resets_settling() {
        let mut step = [-1.0; 128];
        step[0] = 0.0;
        step[15] = -1.25;
        step[50] = -0.98;
        let m = step_or_burst_response(&step, 48_000.0, 0.0, -1.0, 24).unwrap();
        assert!((m.overshoot_percent - 25.0).abs() < 1e-12);
        assert!(matches!(m.settling_seconds,Some(s) if (s-51.0/48_000.0).abs()<1e-12));
        assert_eq!(
            step_or_burst_response(&step, 48_000.0, 0.0, -1.0, 100)
                .unwrap()
                .settling_seconds,
            None
        );
    }

    #[test]
    fn unity_response_repeats_without_pre_ringing_or_step_overshoot() {
        for peak in [127, 128, 129] {
            let mut impulse = [0.0; 512];
            impulse[peak] = 1.0;
            let result = impulse_response(&impulse, 48_000.0, 16).unwrap();
            assert_eq!(result.peak_sample, peak as f64);
            // The Hilbert envelope may have skirts. Don't mistake them for
            // measured energy before the impulse in a direct loopback.
            assert_eq!(result.pre_peak_energy_fraction, 0.0);
        }
        // Identical unity response across negative, positive and offset levels.
        for (baseline, target) in [(0.0, 1.0), (0.0, -1.0), (0.5, 0.75)] {
            let response =
                step_or_burst_response(&[target; 128], 48_000.0, baseline, target, 16).unwrap();
            assert_eq!(response.overshoot_percent, 0.0);
            assert_eq!(response.settling_seconds, Some(0.0));
        }
    }

    fn dc_blocked_step(rate: f64, tau: f64) -> (Vec<f64>, Vec<f64>) {
        let amplitude = 10f64.powf(-12.0 / 20.0);
        let n = (rate / 2.0) as usize;
        let after: Vec<f64> = (0..n)
            .map(|i| f64::from((amplitude * (-(i as f64) / rate / tau).exp()) as f32))
            .collect();
        (vec![0.0; (rate / 20.0).ceil() as usize], after)
    }
    fn mean(x: &[f64]) -> f64 {
        x.iter().sum::<f64>() / x.len() as f64
    }
    const RATES: [f64; 6] = [44_100.0, 48_000.0, 88_200.0, 96_000.0, 176_400.0, 192_000.0];

    #[test]
    fn a_final_value_near_zero_gives_no_percentage() {
        for rate in RATES {
            let w = (rate / 20.0).ceil() as usize;
            for tau in [0.005, 0.01, 0.03] {
                let (before, after) = dc_blocked_step(rate, tau);
                let settled = &after[after.len() - w..];
                assert!(!step_change_resolved(&before, settled), "{rate} {tau}");
                // The unguarded ratio is what used to reach the screen.
                if let Ok(r) = step_or_burst_response(&after, rate, 0.0, mean(settled), w / 5) {
                    assert!(r.overshoot_percent > 1e3, "{}", r.overshoot_percent);
                }
            }
            // A constant residue of a flushed filter, and a mean left by hum.
            let zero = vec![0.0; w];
            assert!(!step_change_resolved(&zero, &vec![1e-20; w]));
            let hum: Vec<f64> = (0..w)
                .map(|i| 5e-7 * (std::f64::consts::TAU * 50.0 * i as f64 / rate).sin())
                .collect();
            assert!(!step_change_resolved(&hum, &hum));
        }
    }

    #[test]
    fn a_real_final_value_keeps_its_percentage() {
        for rate in RATES {
            let w = (rate / 20.0).ceil() as usize;
            let amplitude = 10f64.powf(-12.0 / 20.0);
            // Unity, -60 dB, a downward polarity, and a slowly settling path.
            for gain in [1.0, 0.001, -0.5] {
                let settled = vec![amplitude * gain; w];
                assert!(
                    step_change_resolved(&vec![0.0; w], &settled),
                    "{rate} {gain}"
                );
            }
            let creeping: Vec<f64> = (0..w)
                .map(|i| amplitude * (1.0 - (-(0.45 + i as f64 / rate) / 0.1).exp()))
                .collect();
            assert!(step_change_resolved(&vec![0.0; w], &creeping));
            // Dither at the 24-bit step on both plateaus.
            let dither = |level: f64| -> Vec<f64> {
                (0..w)
                    .map(|i| level + 1.2e-7 * ((i * 7919 % 101) as f64 / 101.0 - 0.5))
                    .collect()
            };
            assert!(step_change_resolved(&dither(0.0), &dither(amplitude)));
        }
    }

    /// The change must stand ten times clear of the noise, the tilt across the
    /// window and the 24-bit step: the expected answer follows from the inputs.
    #[test]
    fn the_change_is_judged_against_noise_tilt_and_the_24_bit_step() {
        for rate in RATES {
            let w = (rate / 20.0).ceil() as usize / 2 * 2;
            for change in [0.25, 0.01, 1.0e-5] {
                for (noise, tilt) in [(0.0_f64, 0.0_f64), (1.0, 0.0), (0.0, 1.0)] {
                    for ratio in [5.0, 20.0] {
                        // `ratio` times smaller than the change.
                        let size = change / ratio;
                        let plateau = |level: f64| -> Vec<f64> {
                            (0..w)
                                .map(|i| {
                                    let sign = if i % 2 == 0 { 1.0 } else { -1.0 };
                                    let along = i as f64 / w as f64 - 0.5;
                                    level + size * (noise * sign + tilt * along)
                                })
                                .collect()
                        };
                        let spread = (size * noise.max(tilt)).max(f64::powi(2.0, -23));
                        let truth = change >= 10.0 * spread;
                        let found = step_change_resolved(&plateau(0.0), &plateau(change));
                        println!(
                            "TSV10\t{rate}\tchange {change} noise {} tilt {}\t{truth}\t{found}",
                            size * noise,
                            size * tilt
                        );
                        assert_eq!(found, truth, "{rate} {change} {noise} {tilt} {ratio}");
                    }
                }
            }
        }
    }
}
