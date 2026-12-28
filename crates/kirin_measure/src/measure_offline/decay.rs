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
    if !xx.is_finite() || !yy.is_finite() || !xy.is_finite() || xx <= 0.0 || yy <= 0.0 || xy >= 0.0
    {
        return None;
    }
    let ratio = xy * xy / (xx * yy);
    if !ratio.is_finite() {
        return None;
    }
    let r_squared = ratio.min(1.0);
    let rt60_seconds = -60.0 * xx / xy;
    (rt60_seconds.is_finite() && r_squared >= 0.95).then_some(DecayFit {
        rt60_seconds,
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
            let ratio = (sum / p).min(1.0);
            if ratio > 0.0 && ratio.is_finite() {
                energy_db[i] = Some(10.0 * ratio.log10());
            }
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

/// The floor of one window between two frequencies, where it is known.
pub(crate) type WindowFloor<'a> = &'a dyn Fn(&[f64], f64, f64) -> Option<f64>;

/// Finite observation only. No inference of T20/T30/RT60 or a bound on
/// omitted energy from an impulse train that may have been cut short.
pub struct ObservedBand {
    pub center_hz: f64,
    pub remaining_db: Vec<Option<f64>>,
}

/// Half-overlapped Hann analysis with squared overlap compensation. The
/// first slice starts at the independently located peak: we take its actual
/// right half directly, without including pre-ringing or assuming silence.
/// Each subsequent window lies wholly within the measured linear section.
/// Same axes for every band. Only settled, supported frequencies are used.
pub(crate) fn observed_bands(
    h: &[f64],
    fs: f64,
    limit: f64,
    bound: f64,
    local: WindowFloor<'_>,
) -> Option<Vec<ObservedBand>> {
    const N: usize = 1024;
    const HOP: usize = N / 2;
    if !bound.is_finite()
        || bound <= 0.
        || !limit.is_finite()
        || limit >= fs / 2.
        || h.len() < N + HOP
        || h.len() / HOP > 16
    {
        return None;
    }
    let hann = |i: usize| 0.5 - 0.5 * (std::f64::consts::TAU * i as f64 / N as f64).cos();
    let input = h
        .iter()
        .enumerate()
        .map(|(i, &y)| {
            let w = hann(i % HOP);
            y / w.hypot(1. - w)
        })
        .collect::<Vec<_>>();
    let win = waterfall(&input, fs, N, HOP).ok()?;
    let mut first = vec![None; N / 2 + 1];
    // Same coherent-bin scaling as waterfall() for non-DC interior bins.
    let scale = 4. / N as f64;
    for (k, bin) in first.iter_mut().enumerate().skip(1) {
        let z: Complex<f64> = input[..HOP]
            .iter()
            .enumerate()
            .map(|(j, v)| {
                let angle = -std::f64::consts::TAU * (k * j) as f64 / N as f64;
                Complex::from_polar(*v * hann(j + HOP), angle)
            })
            .sum();
        let mag = z.norm() * scale;
        if mag.is_finite() && mag > 1e-15 {
            *bin = Some(20. * mag.log10());
        }
    }
    let window: Vec<_> = (0..N).map(hann).collect();
    let sum: f64 = window.iter().sum();
    let width = 2_f64.powf(1. / 6.);
    let mut result = Vec::new();
    for index in 0..33 {
        let center = 48. * (10000_f64 / 48.).powf(index as f64 / 32.);
        let lower = center / width;
        let upper = center * width;
        if upper >= limit * 0.96 || upper - lower < 3. * win.bin_hz {
            continue;
        }
        let lo = (lower / win.bin_hz).ceil() as usize;
        let hi = (upper / win.bin_hz).floor() as usize;
        if !(1..N / 2).contains(&lo) || hi >= N / 2 || hi < lo + 2 {
            continue;
        }
        let power = |s: &Vec<Option<f64>>| -> Option<f64> {
            s.get(lo..=hi)?
                .iter()
                .try_fold(0., |v, x| Some(v + 10_f64.powf((*x)? / 10.)))
        };
        let Some(powers) = std::iter::once(&first)
            .chain(win.slices_dbfs.iter())
            .map(power)
            .collect::<Option<Vec<_>>>()
        else {
            continue;
        };
        // A compensated window can amplify the input error by sqrt(2)
        // and the one-sided amplitude scaling by two. Preserve a 20 dB
        // margin over the independent inverse-operator noise bound.
        // The band's own floor as a per-sample bound (it already carries the
        // factor ten); the common bound where that is not known.
        let edges = (lo as f64 * win.bin_hz, hi as f64 * win.bin_hz);
        let bound = local(&window, edges.0, edges.1).map_or(bound, |a| a / (10. * sum));
        let floor = (hi - lo + 1) as f64 * (20. * std::f64::consts::SQRT_2 * bound).powi(2);
        let n = powers.len();
        let mut cumulative = powers;
        for j in (0..n - 1).rev() {
            cumulative[j] += cumulative[j + 1];
        }
        let total = cumulative[0];
        if !total.is_finite() || total <= floor * n as f64 {
            continue;
        }
        let mut remaining_db = Vec::with_capacity(n);
        let mut measured = 0;
        for (j, power) in cumulative.into_iter().enumerate() {
            let db = 10. * (power / total).log10();
            if power > floor * (n - j) as f64 && db.is_finite() && db <= 0. {
                remaining_db.push(Some(db));
                measured += 1;
            } else {
                remaining_db.push(None);
            }
        }
        if measured >= 2 {
            result.push(ObservedBand {
                center_hz: center,
                remaining_db,
            });
        }
    }
    Some(result)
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

#[cfg(test)]
mod n1749_decay_numeric {
    use super::*;

    #[test]
    fn n1749_underflow_is_missing_not_infinite_db() {
        for rate in [44_100.0, 48_000.0, 96_000.0, 192_000.0] {
            let mut window = [0.0; 64];
            window[0] = 0.5;
            window[63] = 1e-160; // positive squared power, but normalized ratio may be subnormal
            let d = energy_decay(&window, 0, rate, Some(-140.0)).unwrap();
            assert!(d.energy_db.iter().flatten().all(|v| v.is_finite()));
            assert_eq!(d.energy_db[0], Some(0.0));
            // Bounded f64 amplitude at the other end forces a zero normalized ratio.
            window[0] = 1e12;
            let d = energy_decay(&window, 0, rate, Some(-140.0)).unwrap();
            assert_eq!(d.energy_db[63], None);
            assert!(d.energy_db.iter().flatten().all(|v| v.is_finite()));
            assert!(d.edt.is_none() && d.t20.is_none() && d.t30.is_none());
        }
    }
}
