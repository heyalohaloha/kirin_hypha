//! Order separation and the floors of its windows: noise, fixed lines, rounding
//! and what the frame cut off. The linear response is read here; the harmonics
//! are read around each frequency (`sweep_local.rs`) and held to these floors.
//!
//! "Floor" here always means the whole limit a value must exceed, margins
//! included.
use super::sweep_lines::{lines, repeats, WindowResponse};
use super::*;

/// What the path's output does outside the analysed frame.
#[derive(Clone, Copy, Default)]
pub struct Outside<'a> {
    /// The samples that follow the frame: a path still sounding there was cut
    /// off, which the frame's circular analysis cannot tell from distortion.
    pub after: &'a [f32],
    /// The output once the sweep has died away: hum and noise on their own.
    pub quiet: &'a [f32],
}

/// The excitation, the capture noise and the fixed lines, as |FFT| / frame count.
pub(super) struct OrderFloor {
    noise: f64,
    excitation: Vec<f64>,
    lines: Vec<(f64, f64)>,
    // The quiet output without its lines, to tell whether takes share noise.
    rest: Vec<Complex<f64>>,
    // Without a quiet output to read lines from, the whole quiet RMS may sit in
    // one line anywhere: that amplitude, else zero.
    anywhere: f64,
    windows: std::sync::Arc<Vec<WindowResponse>>,
    // The same separation applied to what was cut off: by linearity, exactly
    // what the cut adds to each order window.
    cut_off: Option<Box<Separated>>,
}

#[path = "sweep_local_floor.rs"]
mod local_floor;

/// One least-significant 24-bit step as a single line: rounding that follows
/// the signal is not noise and no silence shows it.
const ROUNDING: f64 = 1. / (1u64 << 25) as f64;

/// Three takes of one deterministic harmonic agree as complex numbers. Noise
/// and hum, which move between takes, do not.
const TAKE_AGREEMENT: f64 = 0.1;

/// The range a rejected point reports is the range of its own three readings.
pub(super) fn coherent_only(
    read: &[local::Readings; 3],
    levels: [&[[Option<Level>; 4]]; 3],
    mut rows: Vec<[Repeatability; 4]>,
) -> Vec<[Repeatability; 4]> {
    for (i, row) in rows.iter_mut().enumerate() {
        for (j, verdict) in row.iter_mut().enumerate() {
            let Repeatability::Measured { .. } = *verdict else {
                continue;
            };
            let [Some(a), Some(b), Some(c)] = [0, 1, 2].map(|t| read[t][i][j].map(|v| v.z)) else {
                continue;
            };
            let limit = TAKE_AGREEMENT * a.norm().min(b.norm()).min(c.norm());
            if (a - b).norm().max((a - c).norm()).max((b - c).norm()) > limit {
                let (mut min_db, mut max_db) = (f64::INFINITY, f64::NEG_INFINITY);
                for take in levels {
                    if let Some(Level::ObservedDb(db)) = take[i][j] {
                        (min_db, max_db) = (min_db.min(db), max_db.max(db));
                    }
                }
                *verdict = Repeatability::Varying { min_db, max_db };
            }
        }
    }
    rows
}

/// The top of the excited band: below where the sweep's 10 ms end fade starts
/// to weaken the excitation. A harmonic at or above it is not shown.
pub(super) fn top_hz(fs: f64, limit: f64) -> f64 {
    let seconds = f64::from(RESPONSE_FRAMES) / fs;
    let fade = limit * (-0.01 * (limit / RESPONSE_SWEEP_START_HZ).ln() / seconds).exp();
    fade.min(0.96 * limit)
}

// How far around the peak the arrival must match the ideal one, how closely
// (summed square over the peak's square), and how large another arrival may be.
const ARRIVAL_SHAPE_SAMPLES: usize = 32;
const ARRIVAL_SHAPE_MISMATCH: f64 = 1e-5;
const RIVAL_ARRIVAL: f64 = 0.5;

impl Separated {
    /// The limit at one window of the linear part (response, waterfall, decay
    /// band) between two frequencies; None while only the common bound is known.
    pub(super) fn local_limit(&self, weights: &[f64], low_hz: f64, high_hz: f64) -> Option<f64> {
        let floor = self.reference_floor.as_ref()?;
        let sum: f64 = weights.iter().sum();
        let power: f64 = weights.iter().map(|w| w * w).sum();
        let window = (sum, power, weights.len());
        let own = floor.limit(window, low_hz, high_hz, self.fs, self.limit)?;
        Some(own + self.gaps.per_sample() * sum)
    }

    /// Attach the excitation and what the output did outside the frame, so each
    /// order window gets its own limit (the floor a value must exceed). The
    /// capture noise never goes below what one 24-bit step can hide. Either
    /// slice of `outside` may be empty when the capture has none.
    pub fn with_reference(
        mut self,
        source: &[f32],
        floor: crate::measure_probe_response::SweepNoiseFloor,
        outside: Outside<'_>,
    ) -> Option<Self> {
        let Outside { after, quiet } = outside;
        let n = RESPONSE_FRAMES as usize;
        if !floor.is_usable()
            || source.len() != n
            || quiet.iter().chain(after).any(|v| !v.is_finite())
        {
            return None;
        }
        let mut x: Vec<_> = source
            .iter()
            .map(|v| Complex::new(f64::from(*v), 0.))
            .collect();
        if crate::measure_cancel::cancelled() {
            return None;
        }
        FftPlanner::<f64>::new().plan_fft_forward(n).process(&mut x);
        let readable = quiet.len() >= 4096;
        // Noise that is only there after the sound (a gate that opened, dither
        // that starts with it) is in the quiet output and not in the floor
        // measured before: the larger of the two counts.
        let afterwards = if readable {
            let power: f64 = quiet.iter().map(|&v| f64::from(v).powi(2)).sum();
            (power / quiet.len() as f64 / n as f64).sqrt()
        } else {
            0.
        };
        let cut_off = if after.is_empty() {
            None
        } else {
            let mut h: Vec<_> = after
                .iter()
                .take(n)
                .map(|v| Complex::new(f64::from(*v), 0.))
                .collect();
            h.resize(n, Complex::default());
            if crate::measure_cancel::cancelled() {
                return None;
            }
            FftPlanner::<f64>::new().plan_fft_forward(n).process(&mut h);
            let mut inverse = vec![Complex::default(); n];
            for i in 1..n / 2 {
                let f = i as f64 * self.fs / n as f64;
                if f > RESPONSE_SWEEP_START_HZ && f < self.limit && x[i].norm() > 0. {
                    let z = h[i] / x[i] * Self::band_weight(f, self.limit);
                    inverse[i] = z;
                    inverse[n - i] = z.conj();
                }
            }
            Some(Box::new(self.blank().cut(inverse)?))
        };
        let noise = floor
            .capture
            .max(afterwards)
            .max(2_f64.powi(-24) / (n as f64).sqrt());
        let windows = self.window_responses()?;
        let (lines, rest) = if readable {
            lines(quiet, self.fs, self.limit)?
        } else {
            Default::default()
        };
        self.reference_floor = Some(std::sync::Arc::new(OrderFloor {
            noise,
            excitation: x[..n / 2].iter().map(|z| z.norm() / n as f64).collect(),
            lines,
            rest,
            anywhere: if readable {
                0.
            } else {
                noise * (n as f64 / 2.).sqrt()
            },
            windows,
            cut_off,
        }));
        if let Some(record) = &mut self.record {
            record.floor = self.reference_floor.clone();
        }
        Some(self)
    }

    /// The weights an order is read with: the one place that names a window.
    pub(super) fn weights(&self, order: usize) -> Vec<f64> {
        let part = if order == 1 {
            &self.linear
        } else {
            &self.orders[order - 2]
        };
        Self::tapered(&vec![1.; part.len()])
    }

    /// The window shapes depend on the rate alone and cost a long transform
    /// each, so the takes of one measurement share them.
    fn window_responses(&self) -> Option<std::sync::Arc<Vec<WindowResponse>>> {
        type Kept = (u64, std::sync::Arc<Vec<WindowResponse>>);
        static KEPT: std::sync::Mutex<Option<Kept>> = std::sync::Mutex::new(None);
        let kept = KEPT.lock().unwrap_or_else(|e| e.into_inner());
        if let Some((rate, windows)) = kept.as_ref() {
            if *rate == self.fs.to_bits() {
                return Some(windows.clone());
            }
        }
        drop(kept);
        let windows = std::sync::Arc::new(
            (1..=MAX_ORDER)
                .map(|order| WindowResponse::new(&self.weights(order), self.fs))
                .collect::<Option<Vec<_>>>()?,
        );
        let mut kept = KEPT.lock().unwrap_or_else(|e| e.into_inner());
        *kept = Some((self.fs.to_bits(), windows.clone()));
        Some(windows)
    }

    pub(super) fn tolerance_at(&self, order: usize, output_hz: f64) -> f64 {
        match self.reference_floor {
            Some(_) => self.noise_under(&self.weights(order), output_hz),
            None => self.tolerance,
        }
    }

    /// Noise amplitude of a transform taken through `weights`, whatever their
    /// length and shape: noise * sqrt(sum(w^2) / n) / weakest excitation
    /// within three resolution widths of `output_hz`.
    fn noise_under(&self, weights: &[f64], output_hz: f64) -> f64 {
        let Some(floor) = &self.reference_floor else {
            return self.tolerance;
        };
        let n = RESPONSE_FRAMES as usize;
        let power: f64 = weights.iter().map(|w| w * w).sum();
        let bin = self.fs / n as f64;
        let lobe = 3. * self.fs / weights.len() as f64;
        let low = ((output_hz - lobe).max(RESPONSE_SWEEP_START_HZ) / bin).ceil() as usize;
        let high = ((output_hz + lobe).min(self.limit) / bin).floor() as usize;
        let weakest = floor.excitation.get(low..=high).map_or(0., |band| {
            band.iter().copied().fold(f64::INFINITY, f64::min)
        });
        if weakest > 0. && weakest.is_finite() {
            floor.noise * (power / n as f64).sqrt() / weakest
        } else {
            f64::INFINITY
        }
    }

    /// What fixed lines of the quiet output, and rounding that follows the
    /// signal, can put into this order window at `output_hz`, on the same scale
    /// as the windowed transform. These are bounds, so no margin multiplies them.
    pub(super) fn fixed_at(&self, order: usize, output_hz: f64) -> f64 {
        let Some(floor) = &self.reference_floor else {
            return 0.;
        };
        let n = RESPONSE_FRAMES as usize;
        let bin = self.fs / n as f64;
        let window = &floor.windows[order - 1];
        let divided = |hz: f64| -> f64 {
            let g = (hz / bin) as usize;
            let weakest = floor.excitation.get(g..=g + 1).map_or(0., |band| {
                band.iter().copied().fold(f64::INFINITY, f64::min)
            });
            let weight = Self::band_weight(hz, self.limit);
            if weight == 0. {
                0.
            } else if weakest > 0. {
                weight / weakest
            } else {
                f64::INFINITY
            }
        };
        let own = (floor.anywhere + ROUNDING) * window.at(0.) * divided(output_hz);
        let fixed: f64 = floor
            .lines
            .iter()
            .map(|&(hz, amplitude)| amplitude * window.at(output_hz - hz) * divided(hz))
            .sum();
        // Read as an upper bound, like a line.
        let cut = floor.cut_off.as_ref().map_or(0., |c| {
            1.5 * c.phasor(order, output_hz / order as f64).norm()
        });
        (own + fixed) / n as f64 + cut
    }

    fn phasor(&self, order: usize, hz: f64) -> Complex<f64> {
        let step = -2. * PI * hz * order as f64 / self.fs;
        let part = if order == 1 {
            &self.linear
        } else {
            &self.orders[order - 2]
        };
        part.iter()
            .zip(self.weights(order))
            .enumerate()
            .map(|(i, (x, w))| Complex::from_polar(x * w, step * i as f64))
            .sum()
    }

    pub(super) fn cut(mut self, mut h: Vec<Complex<f64>>) -> Option<Self> {
        let n = h.len();
        let l = (n - 1) as f64 / (self.limit / RESPONSE_SWEEP_START_HZ).ln();
        let before = (0.42 * l * 2_f64.ln()).floor() as usize;
        self.record = Some(LinearRecord::from_spectrum(
            &h,
            before,
            self.fs,
            self.limit,
            self.tolerance,
        )?);
        if crate::measure_cancel::cancelled() {
            return None;
        }
        FftPlanner::<f64>::new().plan_fft_inverse(n).process(&mut h);
        // For this exact sweep generation law (N-1, not N), the kth output
        // has a time lead L ln k. Equal log sweep rates give the same
        // amplitude in the normalized inverse at each *output* frequency.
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
        self.linear = section(1)?;
        let after = (n as f64 * 0.45).floor() as isize;
        self.trace_linear = (-(before as isize)..=after)
            .map(|j| h[j.rem_euclid(n as isize) as usize].re / n as f64)
            .collect();
        self.orders = (2..=MAX_ORDER).map(section).collect::<Option<_>>()?;
        Some(self)
    }

    /// The same operator on a flat, undistorted path with no floor at all.
    pub(super) fn ideal(&self) -> Option<Self> {
        let n = RESPONSE_FRAMES as usize;
        let mut h = vec![Complex::default(); n];
        for i in 1..n / 2 {
            let f = i as f64 * self.fs / n as f64;
            if f > RESPONSE_SWEEP_START_HZ && f < self.limit {
                let z = Complex::new(Self::band_weight(f, self.limit), 0.);
                h[i] = z;
                h[n - i] = z;
            }
        }
        self.blank().cut(h)
    }

    /// Energy before the peak that the path added. The band limit alone puts
    /// about 5.7 % of a flat path there, so the same reading of the main
    /// arrival is taken out. That only holds for one dominant arrival that
    /// still has the ideal shape around its peak: a filtered or split arrival
    /// gets no number.
    pub(super) fn pre_peak_added(&self, peak: usize) -> Option<f64> {
        let ideal = self.ideal()?;
        let (g, h) = (&ideal.trace_linear, &self.trace_linear);
        let top = (0..g.len()).max_by(|&a, &b| g[a].abs().total_cmp(&g[b].abs()))?;
        let scale = h.get(peak)? / g[top];
        let shape = ARRIVAL_SHAPE_SAMPLES;
        let near = h.get(peak.checked_sub(shape)?..=peak + shape)?;
        let flat = g.get(top.checked_sub(shape)?..=top + shape)?;
        let square = |x: f64| x * x;
        let mismatch: f64 = near
            .iter()
            .zip(flat)
            .map(|(a, b)| square(a - scale * b))
            .sum();
        let rival = h
            .iter()
            .enumerate()
            .any(|(i, v)| i.abs_diff(peak) > shape && v.abs() >= RIVAL_ARRIVAL * h[peak].abs());
        if rival || mismatch > ARRIVAL_SHAPE_MISMATCH * square(h[peak]) {
            return None;
        }
        let energy = |x: &[f64]| x.iter().copied().map(square).sum::<f64>();
        let own = square(scale) * energy(&g[..top]);
        Some(((energy(&h[..peak]) - own) / energy(h)).clamp(0., 1.))
    }

    fn blank(&self) -> Self {
        Self {
            linear: Vec::new(),
            record: None,
            trace_linear: Vec::new(),
            orders: Vec::new(),
            body: None,
            tail_native: Vec::new(),
            tail_dense: Vec::new(),
            tail_added: Vec::new(),
            tolerance: 0.,
            reference_floor: None,
            gaps: Default::default(),
            ..*self
        }
    }

    /// The floor of one order in dBc.
    #[cfg(test)]
    pub(super) fn floor_dbc(&self, order: usize, hz: f64) -> Option<f64> {
        let output = hz * order as f64;
        let carrier = self.phasor(1, hz).norm();
        let fixed = NOISE_MARGIN * self.tolerance_at(order, output) + self.fixed_at(order, output);
        Some(20. * (fixed / carrier).log10())
    }

    /// One take on its own: it stands for all three.
    #[cfg(test)]
    pub fn sections(&self) -> Option<Vec<[Option<Level>; 4]>> {
        let body = self.body.as_ref()?;
        let read = local::read([body; 3], self.fs);
        self.rows(NOISE_MARGIN, &read[0])
    }

    /// The margin over random noise for three takes: higher when their noise is
    /// the same, since agreement between them then removes nothing.
    pub(super) fn margin_for(takes: &[Separated; 3]) -> f64 {
        let rest = takes
            .each_ref()
            .map(|t| t.reference_floor.as_ref().map_or(&[][..], |f| &f.rest[..]));
        if repeats(rest) {
            SAME_NOISE_MARGIN
        } else {
            NOISE_MARGIN
        }
    }
}
