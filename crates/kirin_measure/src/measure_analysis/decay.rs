//! U34: offline energy decay and waterfall; raw capture stays immutable.
use super::harmonics::InvalidCapture;
use super::intermodulation::supported_capture;
use rustfft::{num_complex::Complex, FftPlanner};

#[derive(Debug, Clone, Copy, PartialEq)]
pub struct DecayFit {
    /// Extrapolated -60 dB time from the stated measured range.
    pub rt60_seconds: f64,
    pub r_squared: f64,
}
#[derive(Debug, Clone, PartialEq)]
pub struct Decay {
    pub raw: Vec<f64>,
    /// Begins at the verified arrival sample; negative times remain in raw.
    pub aligned: Vec<f64>,
    pub aligned_start_in_raw: usize,
    pub energy_db: Vec<Option<f64>>,
    pub edt: Option<DecayFit>,
    pub t20: Option<DecayFit>,
    pub t30: Option<DecayFit>,
}

fn rate(fs: f64) -> bool {
    (8_000.0..=384_000.0).contains(&fs)
}

fn fit(x: &[Option<f64>], fs: f64, from: f64, to: f64, floor_db: f64) -> Option<DecayFit> {
    if to < floor_db + 10.0 {
        return None;
    }
    // Demand that both boundaries are observed. The final finite integral sample
    // alone is never sufficient evidence of a time interval.
    let a = x.iter().position(|v| v.is_some_and(|db| db <= from))?;
    let b = x.iter().position(|v| v.is_some_and(|db| db <= to))?;
    if b < a + 8 || x[b]? >= to + 1.0 || x[b]? < to - 1.0 {
        return None;
    }
    let n = (b - a + 1) as f64;
    let tx = (n - 1.0) / (2.0 * fs);
    let ty = x[a..=b].iter().try_fold(0.0, |s, g| Some(s + (*g)?))? / n;
    let (xx, yy, xy) =
        x[a..=b]
            .iter()
            .enumerate()
            .try_fold((0.0, 0.0, 0.0), |(xx, yy, xy), (i, g)| {
                let dx = i as f64 / fs - tx;
                let dy = (*g)? - ty;
                Some((xx + dx * dx, yy + dy * dy, xy + dx * dy))
            })?;
    if xx <= 0.0 || yy <= 0.0 || xy >= 0.0 {
        return None;
    }
    let r_squared = (xy * xy / (xx * yy)).min(1.0);
    (r_squared >= 0.95).then_some(DecayFit {
        rt60_seconds: -60.0 * xx / xy,
        r_squared,
    })
}

/// Noise limit is the caller's independently calibrated relative EDC limit.
/// Without it the decay graph is observable but time fits are not claimed.
/// The alignment index must come from an independently verified arrival.
pub fn energy_decay(
    raw: &[f64],
    arrival: usize,
    fs: f64,
    relative_floor_db: Option<f64>,
) -> Result<Decay, InvalidCapture> {
    if !rate(fs) {
        return Err(InvalidCapture::SampleRate);
    }
    if !supported_capture(raw)
        || raw.len().saturating_sub(arrival) < 32
        || relative_floor_db.is_some_and(|v| !v.is_finite() || v >= 0.0)
    {
        return Err(InvalidCapture::Shape);
    }
    let h = &raw[arrival..];
    let p = h.iter().map(|x| x * x).sum::<f64>();
    if p <= 1e-30 {
        return Err(InvalidCapture::MissingPostFundamental);
    }
    let mut sum = 0.0;
    let mut energy_db = vec![None; h.len()];
    for (i, a) in h.iter().enumerate().rev() {
        sum += a * a;
        if sum > 0.0 {
            energy_db[i] = Some(10.0 * (sum / p).min(1.0).log10());
        }
    }
    // A non-negligible energy-bearing signal at the capture's end can give a
    // false steep decay curve simply because the integral ended too early.
    let peak = h.iter().map(|x| x.abs()).fold(0.0, f64::max);
    let has_tail = h[h.len() - 32..]
        .iter()
        .all(|x| x.abs() <= 0.00316228 * peak);
    let f = |a, b| {
        relative_floor_db
            .filter(|_| has_tail)
            .and_then(|floor| fit(&energy_db, fs, a, b, floor))
    };
    let edt = f(0.0, -10.0);
    let t20 = f(-5.0, -25.0);
    let t30 = f(-5.0, -35.0);
    Ok(Decay {
        raw: raw.to_vec(),
        aligned: h.to_vec(),
        aligned_start_in_raw: arrival,
        energy_db,
        edt,
        t20,
        t30,
    })
}

#[derive(Debug, Clone, PartialEq)]
pub struct Waterfall {
    pub bin_hz: f64,
    pub step_seconds: f64,
    pub centers_seconds: Vec<f64>,
    /// One-sided peak dBFS (full-scale sinusoid at a coherent bin is 0 dBFS).
    pub slices_dbfs: Vec<Vec<Option<f64>>>,
}

/// A fixed Hann-window spectrum per complete frame. No zero-filled last frame;
/// the time origin is the beginning of the supplied trace.
pub fn waterfall(h: &[f64], fs: f64, n: usize, hop: usize) -> Result<Waterfall, InvalidCapture> {
    if !rate(fs) {
        return Err(InvalidCapture::SampleRate);
    }
    if !supported_capture(h)
        || !(64..=16384).contains(&n)
        || !n.is_power_of_two()
        || hop == 0
        || hop > n
        || h.len() < n
        || (h.len() - n) / hop + 1 > 4096
    {
        return Err(InvalidCapture::Shape);
    }
    let frame_count = (h.len() - n) / hop + 1;
    if frame_count * (n / 2 + 1) > 2_000_000 {
        return Err(InvalidCapture::Shape);
    }
    let mut planner = FftPlanner::<f64>::new();
    let fft = planner.plan_fft_forward(n);
    let window: Vec<_> = (0..n)
        .map(|i| 0.5 - 0.5 * (std::f64::consts::TAU * i as f64 / n as f64).cos())
        .collect();
    let sum: f64 = window.iter().sum();
    let mut buffer = vec![Complex::new(0.0, 0.0); n];
    let mut centers_seconds = Vec::new();
    let mut slices_dbfs = Vec::new();
    for i in (0..=h.len() - n).step_by(hop) {
        for (k, b) in buffer.iter_mut().enumerate() {
            *b = Complex::new(h[i + k] * window[k], 0.0);
        }
        fft.process(&mut buffer);
        centers_seconds.push((i + n / 2) as f64 / fs);
        slices_dbfs.push(
            buffer[..=n / 2]
                .iter()
                .enumerate()
                .map(|(k, b)| {
                    let scale = if k == 0 || k == n / 2 { 1.0 } else { 2.0 };
                    let amplitude = scale * b.norm() / sum;
                    (amplitude > 1e-15).then(|| 20.0 * amplitude.log10())
                })
                .collect(),
        );
    }
    Ok(Waterfall {
        bin_hz: fs / n as f64,
        step_seconds: hop as f64 / fs,
        centers_seconds,
        slices_dbfs,
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn known_decay_slope_and_raw_alignment() {
        let fs = 48_000.0;
        let mut h = vec![0.0; 30];
        h.extend((0..48000).map(|i| 10.0_f64.powf(-3.0 * i as f64 / fs / 0.5)));
        let d = energy_decay(&h, 30, fs, Some(-90.0)).unwrap();
        assert_eq!(d.raw[..30], [0.0; 30]);
        assert_eq!(d.aligned[0], 1.0);
        for f in [d.edt, d.t20, d.t30] {
            assert!((f.unwrap().rt60_seconds - 0.5).abs() < 0.01);
        }
        assert_eq!(
            energy_decay(&h[..1000], 30, fs, Some(-90.0)).unwrap().t20,
            None
        );
        assert_eq!(energy_decay(&h, 30, fs, None).unwrap().t30, None);
    }
    #[test]
    fn waterfall_stays_calibrated_at_the_tone_bin() {
        let n = 256;
        let s: Vec<_> = (0..3 * n)
            .map(|i| (std::f64::consts::TAU * 12.0 * i as f64 / n as f64).sin())
            .collect();
        let w = waterfall(&s, 48_000.0, n, n / 2).unwrap();
        assert_eq!(w.slices_dbfs.len(), 5);
        assert!((w.centers_seconds[0] - 128.0 / 48_000.0).abs() < 1e-12);
        assert!(w.slices_dbfs.iter().all(|f| f[12].unwrap().abs() < 0.001));
    }
}
