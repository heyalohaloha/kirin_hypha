//! Fixed spectral lines (hum and the like) left in the quiet output, and what
//! one of them can put into an order window. A broadband RMS spreads such a line
//! over every bin and reads more than 30 dB too low at that frequency.
use super::*;

/// Lines kept. Real hum has a handful; the strongest ones decide the limit.
const MOST: usize = 256;
/// Above this multiple of the median amplitude a peak is a line, not noise
/// (noise is what the random term already covers).
const OVER_MEDIAN: f64 = 4.;
/// What is left below this RMS is no noise: only a removed line's own side
/// lobes and rounding, which are alike in every take. A quarter of the noise of
/// one 24-bit dither.
const QUIETEST: f64 = 1. / (1u64 << 26) as f64;
/// The estimate of a line's amplitude is read as an upper bound.
const UPPER: f64 = 1.5;

/// The lines, and the spectrum of everything else.
pub(super) type Lines = (Vec<(f64, f64)>, Vec<Complex<f64>>);

/// What a quiet output holds: `(hz, |FFT| / frame count)` of each line, and the
/// spectrum of everything else.
pub(super) fn lines(quiet: &[f32], fs: f64, limit: f64) -> Option<Lines> {
    let len = quiet.len();
    let n = (4 * len).next_power_of_two();
    let mut x = vec![Complex::<f64>::default(); n];
    let (mut gain, mut energy) = (0., 0.);
    for (i, (slot, v)) in x.iter_mut().zip(quiet).enumerate() {
        // Blackman-Harris: its side lobes (-92 dB) are never taken for lines.
        let t = 2. * PI * i as f64 / (len - 1) as f64;
        let w = 0.35875 - 0.48829 * t.cos() + 0.14128 * (2. * t).cos() - 0.01168 * (3. * t).cos();
        gain += w;
        energy += w * w;
        slot.re = f64::from(*v) * w;
    }
    if crate::measure_cancel::cancelled() {
        return None;
    }
    FftPlanner::<f64>::new().plan_fft_forward(n).process(&mut x);
    let bin = fs / n as f64;
    let low = (RESPONSE_SWEEP_START_HZ / bin).ceil().max(1.) as usize;
    let high = ((limit / bin) as usize).min(n / 2 - 1);
    // Peak amplitude of a sinusoid at each point of the grid.
    let a: Vec<f64> = x[..n / 2].iter().map(|z| 2. * z.norm() / gain).collect();
    let mut sorted = a[low..=high].to_vec();
    sorted.sort_by(f64::total_cmp);
    let strongest = sorted[sorted.len() - 1];
    let threshold = (OVER_MEDIAN * sorted[sorted.len() / 2])
        .max(1e-4 * strongest)
        .max(1e-12);
    let mut found: Vec<(f64, f64)> = (low..=high)
        .filter(|&g| a[g] > threshold && a[g] >= a[g - 1] && a[g] >= a[g + 1])
        .map(|g| (g as f64 * bin, UPPER * a[g] / 2.))
        .collect();
    found.sort_by(|a, b| b.1.total_cmp(&a.1));
    found.truncate(MOST);
    let mut rest = x[low..=high].to_vec();
    // The window's main lobe reaches four bins of the unpadded transform.
    let lobe = 4 * n / len;
    for &(hz, _) in &found {
        let g = ((hz / bin).round() as usize).saturating_sub(low);
        let end = (g + lobe + 1).min(rest.len());
        rest[g.saturating_sub(lobe).min(end)..end].fill(Complex::default());
    }
    let left: f64 = rest.iter().map(Complex::norm_sqr).sum();
    if (2. * left / (n as f64 * energy)).sqrt() < QUIETEST {
        rest.clear();
    }
    Some((found, rest))
}

/// The fixed lines of one quiet output, for a reading that divides single bins.
pub(crate) struct QuietLines {
    lines: Vec<(f64, f64)>,
    fs: f64,
}

impl QuietLines {
    /// None when the quiet output is too short to tell lines from noise, or when
    /// the calculation was cancelled: its caller asks for that before it answers.
    pub(crate) fn read(quiet: &[f32], fs: f64) -> Option<Self> {
        if quiet.len() < 4096 {
            return None;
        }
        let (lines, _) = lines(quiet, fs, fs * RESPONSE_SWEEP_RATE_FRACTION)?;
        Some(Self { lines, fs })
    }

    /// Most those lines can put into |FFT| / `n` at `hz`, over `n` samples.
    pub(crate) fn at(&self, hz: f64, n: usize) -> f64 {
        self.lines
            .iter()
            .map(|&(line, amplitude)| {
                let apart = n as f64 * (PI * (hz - line) / self.fs).sin().abs();
                amplitude * apart.recip().min(1.)
            })
            .sum()
    }
}

/// Whether two of the three takes carry the same noise: a processor that starts
/// its random numbers afresh at every stop does. Agreement between takes then
/// removes nothing.
pub(super) fn repeats(rest: [&[Complex<f64>]; 3]) -> bool {
    [(0, 1), (0, 2), (1, 2)].into_iter().any(|(i, j)| {
        let (a, b) = (rest[i], rest[j]);
        let power = |v: &[Complex<f64>]| v.iter().map(Complex::norm_sqr).sum::<f64>();
        let scale = (power(a) * power(b)).sqrt();
        let cross: Complex<f64> = a.iter().zip(b).map(|(x, y)| x * y.conj()).sum();
        a.len() == b.len() && scale > 0. && cross.norm() >= 0.5 * scale
    })
}

/// |transform of one order window| against the distance from its frequency.
pub(super) struct WindowResponse {
    step: f64,
    magnitude: Vec<f64>,
}

const GRID: usize = 1 << 18;

impl WindowResponse {
    pub(super) fn new(window: &[f64], fs: f64) -> Option<Self> {
        let mut x = vec![Complex::<f64>::default(); GRID];
        for (slot, w) in x.iter_mut().zip(window) {
            slot.re = *w;
        }
        if crate::measure_cancel::cancelled() {
            return None;
        }
        FftPlanner::<f64>::new()
            .plan_fft_forward(GRID)
            .process(&mut x);
        Some(Self {
            step: fs / GRID as f64,
            magnitude: x[..=GRID / 2].iter().map(|z| z.norm()).collect(),
        })
    }

    /// The larger of the two grid points around `distance_hz`.
    pub(super) fn at(&self, distance_hz: f64) -> f64 {
        let i = (distance_hz.abs() / self.step) as usize;
        let last = self.magnitude.len() - 1;
        self.magnitude[i.min(last)].max(self.magnitude[(i + 1).min(last)])
    }
}
