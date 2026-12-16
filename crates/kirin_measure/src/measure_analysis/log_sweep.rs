//! Non-RT log-sweep analysis. Only already qualified, delay-aligned
//! responses enter. Sections are never copied from the excitation or a
//! synthetic "known good" signal. Only the common output band is measured.
use super::{
    Complex, FftPlanner, QualifiedSweepObservation as Take, ResponseBin, PI, RESPONSE_FRAMES,
    RESPONSE_SWEEP_RATE_FRACTION, RESPONSE_SWEEP_START_HZ,
};
use crate::measure_offline::{
    decay,
    harmonics::{repeatability, Level, Repeatability},
    intermodulation::{sweep_harmonics_at, SweepOrder},
    time_response,
};
pub const FREQ: [f64; 31] = [
    20., 25., 31.5, 40., 50., 63., 80., 100., 125., 160., 200., 250., 315., 400., 500., 630., 800.,
    1000., 1250., 1600., 2000., 2500., 3150., 4000., 5000., 6300., 8000., 10000., 12500., 16000.,
    20000.,
];
const MAX_ORDER: usize = 5;
pub struct MeasuredTrace {
    pub samples: Vec<[Option<f64>; 4]>,
    pub bands: Vec<decay::ObservedBand>,
    /// From the full-resolution linear window, never the sparse display trace.
    pub pre_peak_energy_fraction: Option<f64>,
    pub decay_seconds: Option<f64>,
}

pub struct Separated {
    owner: super::MeasureTicket,
    receipt: std::num::NonZeroU64,
    reference: [u8; 32],
    basis: super::PhaseBasis,
    fs: f64,
    limit: f64,
    linear: Vec<f64>,
    orders: Vec<Vec<f64>>,
    // Actual independent noise bound after the same inverse operator.
    tolerance: f64,
}
fn gain(b: &ResponseBin) -> Option<Complex<f64>> {
    let mag = 10_f64.powf(b.gain_db? / 20.);
    let phase = b.phase_radians?;
    (mag.is_finite() && phase.is_finite()).then_some(Complex::from_polar(mag, phase))
}
pub fn inverse_floor(source: &[f32], rate: u32, floor: super::SweepNoiseFloor) -> Option<f64> {
    if !floor.is_usable() || source.len() != RESPONSE_FRAMES as usize {
        return None;
    }
    let n = source.len();
    let f = rate as f64;
    let mut x = source
        .iter()
        .map(|a| Complex::new(f64::from(*a), 0.))
        .collect::<Vec<_>>();
    FftPlanner::<f64>::new().plan_fft_forward(n).process(&mut x);
    let mut weak = f64::INFINITY;
    for (i, b) in x[..n / 2].iter().enumerate() {
        let hz = i as f64 * f / n as f64;
        if hz <= RESPONSE_SWEEP_START_HZ || hz >= f * RESPONSE_SWEEP_RATE_FRACTION {
            continue;
        }
        weak = weak.min(b.norm() / n as f64);
    }
    (weak.is_finite() && weak > 10. * floor.source).then_some(floor.capture / weak)
}
impl Separated {
    pub fn from_measured(take: &Take, rate: u32, inv_floor: f64) -> Option<Self> {
        let n = RESPONSE_FRAMES as usize;
        if !matches!(take.basis, super::PhaseBasis::Aligned { .. })
            || take.rate != rate
            || take.bins().len() != n / 2 + 1
            || !inv_floor.is_finite()
            || inv_floor <= 0.
        {
            return None;
        }
        let fs = rate as f64;
        let f0 = RESPONSE_SWEEP_START_HZ;
        let limit = fs * RESPONSE_SWEEP_RATE_FRACTION;
        let mut h = vec![Complex::default(); n];
        for (i, bin) in take.bins().iter().enumerate() {
            let f = bin.hz;
            if f <= f0 || f >= limit {
                continue;
            }
            // Smooth bandpass outside the reportable region. Missing support
            // inside that band invalidates the response, never fill it.
            let z = gain(bin)? * Self::band_weight(f, limit);
            h[i] = z;
            h[n - i] = z.conj();
        }
        FftPlanner::<f64>::new().plan_fft_inverse(n).process(&mut h);
        // For this exact sweep generation law (N-1, not N), the kth output
        // has a time lead L ln k. Equal log sweep rates give the same
        // amplitude in the normalized inverse at each *output* frequency.
        let l = (n - 1) as f64 / (limit / f0).ln();
        let section = |k: usize| -> Option<Vec<f64>> {
            let early = l * (k as f64).ln();
            let radius = (0.42 * l * ((k + 1) as f64 / k as f64).ln()).floor() as isize;
            if radius < 32 {
                return None;
            }
            let mut v = Vec::with_capacity((2 * radius) as usize);
            for j in -radius..radius {
                let i = (j - early.round() as isize).rem_euclid(n as isize) as usize;
                let sample = h[i].re / n as f64;
                if !sample.is_finite() {
                    return None;
                }
                v.push(sample);
            }
            Some(v)
        };
        let linear = section(1)?;
        let mut orders = Vec::new();
        for k in 2..=MAX_ORDER {
            orders.push(section(k)?);
        }
        Some(Self {
            owner: take.ticket,
            receipt: take.capture_id,
            reference: take.source_digest,
            basis: take.basis,
            fs,
            limit,
            linear,
            orders,
            tolerance: inv_floor,
        })
    }
    // Reject unsupported sections and repeat disagreement. A taper limits
    // leakage when separating orders; it is NOT used for tail/decay analysis.
    fn tapered(input: &[f64]) -> Vec<f64> {
        let edge = input.len() / 6;
        input
            .iter()
            .enumerate()
            .map(|(j, x)| {
                let k = j.min(input.len() - 1 - j).min(edge);
                x * (0.5 - 0.5 * (PI * k as f64 / edge as f64).cos())
            })
            .collect()
    }
    pub fn sections(&self) -> Option<Vec<[Option<Level>; 4]>> {
        let first = Self::tapered(&self.linear);
        let higher = self
            .orders
            .iter()
            .map(|x| Self::tapered(x))
            .collect::<Vec<_>>();
        let parts = higher
            .iter()
            .enumerate()
            .map(|(j, h)| SweepOrder {
                order: j + 2,
                impulse: h,
                scale: 1.,
            })
            .collect::<Vec<_>>();
        let mut out = Vec::with_capacity(FREQ.len());
        for hz in FREQ {
            let mut row = [None; 4];
            if hz < self.fs * 0.5 {
                let fundamental = SweepOrder {
                    order: 1,
                    impulse: &first,
                    scale: 1.,
                };
                let carrier = first
                    .iter()
                    .enumerate()
                    .map(|(i, x)| Complex::from_polar(*x, -2. * PI * hz * i as f64 / self.fs))
                    .sum::<Complex<f64>>()
                    .norm();
                if carrier > 10. * self.tolerance {
                    for (k, v) in sweep_harmonics_at(fundamental, &parts, hz, self.fs).ok()? {
                        row[k - 2] = Some(match v {
                            _ if hz * k as f64 >= 0.96 * self.limit => Level::OutOfRange,
                            Level::ObservedDb(db)
                                if carrier * 10_f64.powf(db / 20.) <= 10. * self.tolerance =>
                            {
                                Level::BelowFloor
                            }
                            _ => v,
                        });
                    }
                }
            }
            out.push(row);
        }
        Some(out)
    }
    fn band_weight(f: f64, limit: f64) -> f64 {
        let f0 = RESPONSE_SWEEP_START_HZ;
        let ramp = ((f - f0) / f0)
            .min((limit - f) / (0.04 * limit))
            .clamp(0., 1.);
        0.5 - 0.5 * (PI * ramp).cos()
    }
    // The log sweep's frequency taper followed by a short time aperture is
    // not unity, even just inside the passband. Compute its exact coherent
    // weight on this FFT grid. This is an operator normalization, not an
    // additional capture; it cannot create a missing bin or lower the floor.
    // Symmetry about the actual sample at t=0 (not a half-sample boundary)
    // makes this weight real: no phase or group delay correction is implied.
    fn windowed_linear(&self, n: usize) -> Option<(Vec<f64>, Vec<Complex<f64>>)> {
        let center = self.linear.len() / 2;
        if center < 3 || center * 2 != self.linear.len() || center >= n / 2 {
            return None;
        }
        let mut weights = vec![Complex::<f64>::default(); n];
        for i in 1..n / 2 {
            let c = Self::band_weight(i as f64 * self.fs / n as f64, self.limit);
            weights[i].re = c;
            weights[n - i].re = c;
        }
        let mut planner = FftPlanner::<f64>::new();
        planner.plan_fft_inverse(n).process(&mut weights);
        let mut linear = vec![0.; n];
        let edge = self.linear.len() / 6;
        for (j, &value) in self.linear.iter().enumerate() {
            let k = (center - j.abs_diff(center)).min(edge);
            let win = 0.5 - 0.5 * (PI * k as f64 / edge as f64).cos();
            let i = (j + n - center) % n;
            linear[j] = value * win;
            weights[i] = Complex::new(weights[i].re * win / n as f64, 0.);
        }
        weights[center..n - center].fill(Complex::default());
        planner.plan_fft_forward(n).process(&mut weights);
        Some((linear, weights))
    }
    /// The selected interval is a real measurement window. Pad its FFT to
    /// the exact sweep grid, not to fake additional captured tail samples.
    pub fn linear_response(&self, take: &mut Take) -> Option<()> {
        let n = RESPONSE_FRAMES as usize;
        let center = self.linear.len() / 2;
        if center == 0
            || center >= n / 2
            || self.fs != f64::from(take.rate)
            || self.owner != take.ticket
            || self.receipt != take.capture_id
            || self.reference != take.source_digest
            || self.basis != take.basis
            || take.bins.len() != n / 2 + 1
        {
            return None;
        }
        let (linear, weights) = self.windowed_linear(n)?;
        let gd = crate::measure_group_delay::impulse_group_delay_inner(
            &linear,
            take.rate,
            [20., 20000_f64.min(self.limit * 0.96)],
            self.tolerance / n as f64,
        )?;
        let mut h = linear
            .into_iter()
            .map(|v| Complex::new(v, 0.))
            .collect::<Vec<_>>();
        h.rotate_left(center);
        FftPlanner::<f64>::new().plan_fft_forward(n).process(&mut h);
        let mut previous: Option<f64> = None;
        let tau = 2. * PI;
        for (i, bin) in take.bins.iter_mut().enumerate() {
            let weight = weights[i].re;
            bin.group_delay_seconds = None;
            let Some(t) = gd[i].delay_samples.filter(|_| {
                weight.is_finite()
                    && weight >= 0.5
                    && weights[i].im.abs() <= 1.0e-10
                    && bin.gain_db.is_some()
                    && bin.phase_radians.is_some()
                    && h[i].norm() > 10. * self.tolerance
            }) else {
                previous = None;
                bin.gain_db = None;
                bin.phase_radians = None;
                continue;
            };
            let mut phi = h[i].arg();
            if let Some(prev) = previous {
                phi += ((prev - phi) / tau).round() * tau;
                if super::ambiguous_phase_edge(prev, phi) {
                    previous = None;
                    bin.phase_radians = None;
                    continue;
                }
            }
            bin.gain_db = Some(20. * (h[i].norm() / weight).log10());
            bin.phase_radians = Some(phi);
            bin.group_delay_seconds = Some((t - center as f64) / self.fs);
            previous = Some(phi);
        }
        Some(())
    }
    pub fn aligned_trace(&self) -> Option<MeasuredTrace> {
        let n = self.linear.len();
        let midpoint = n / 2;
        let window = time_response::impulse_response(
            &self.linear,
            self.fs,
            (self.fs * 0.001).ceil() as usize,
        )
        .ok()?;
        let peak = window.peak_sample.round() as usize;
        if peak.abs_diff(midpoint) > n / 4 {
            return None;
        }
        let amp = self.linear[peak].abs();
        if amp <= 10. * self.tolerance {
            return None;
        }
        let floor_db = 20. * (self.tolerance / amp).log10();
        let tail = decay::energy_decay(&self.linear, peak, self.fs, Some(floor_db)).ok();
        // At most one actual sample in each bucket, never interpolation or
        // a smoothed peak. Keep the exact measured peak in the centre.
        let mut out = Vec::new();
        for offset in -16i32..16 {
            let distance = ((n / 5) as f64)
                .powf(offset.unsigned_abs() as f64 / 16.)
                .round() as i64;
            let j = if offset == 0 {
                peak
            } else {
                usize::try_from(peak as i64 + i64::from(offset.signum()) * distance).ok()?
            };
            let db = tail
                .as_ref()
                .and_then(|r| r.energy_db.get(j.checked_sub(peak)?).copied().flatten());
            out.push([
                Some((j as f64 - midpoint as f64) * 1000. / self.fs),
                Some(*self.linear.get(j)?),
                db,
                window.envelope.get(j).copied(),
            ]);
        }
        // Only the observed linear section from the measured arrival.
        // No harmonics, extension, assumed room tail, or extrapolated RT60.
        let bands =
            decay::observed_bands(&self.linear[peak..], self.fs, self.limit, self.tolerance)
                .unwrap_or_default();
        // The offline detector already requires the observed tail to stay
        // below -60 dB for the full hold. Do not infer it from decay bands
        // or report a threshold at or below the inverse noise bound.
        let pre_peak_energy_fraction = Some(window.pre_peak_energy_fraction)
            .filter(|v| (0.0..=1.0).contains(v) && peak > 0 && peak + 1 < n);
        let decay_seconds = window.decay_seconds.filter(|s| {
            s.is_finite()
                && *s > 0.
                && amp * 0.001 > self.tolerance
                && *s * self.fs + window.peak_sample < n as f64
        });
        Some(MeasuredTrace {
            samples: out,
            bands,
            pre_peak_energy_fraction,
            decay_seconds,
        })
    }
}
pub fn repeated_orders(sections: &[Separated; 3]) -> Option<Vec<[Repeatability; 4]>> {
    let [first, second, third] = sections;
    if first.receipt == second.receipt
        || first.receipt == third.receipt
        || second.receipt == third.receipt
        || sections.iter().any(|s| {
            s.owner != first.owner
                || s.reference != first.reference
                || s.basis != first.basis
                || s.fs != first.fs
        })
    {
        return None;
    }
    let a = sections[0].sections()?;
    let b = sections[1].sections()?;
    let c = sections[2].sections()?;
    Some(
        (0..FREQ.len())
            .map(|i| std::array::from_fn(|k| repeatability([a[i][k], b[i][k], c[i][k]])))
            .collect(),
    )
}
