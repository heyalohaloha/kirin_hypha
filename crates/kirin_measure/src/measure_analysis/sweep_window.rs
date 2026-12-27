//! Single causal linear-response aperture, no new capture samples.
//! The old order-separation aperture remains independently owned.
use super::{Complex, FftPlanner, Separated, PI};
/// The response and group delay at one grid frequency, where they can be read.
pub(super) type Read = Option<(Complex<f64>, f64)>;
#[derive(Clone, Copy)]
pub(super) struct ReadWindow {
    before: usize,
    after: usize,
    edge_before: usize,
    edge_after: usize,
}
impl ReadWindow {
    pub(super) fn long(n: usize, before: usize) -> Option<Self> {
        let after = (n as f64 * 0.45).floor() as usize;
        if before < 6 || after < 6 || before + after >= n {
            return None;
        }
        Some(Self {
            before,
            after,
            edge_before: before / 3,
            edge_after: after / 6,
        })
    }
    pub(super) fn shorter_tail(&self, factor: f64) -> Option<Self> {
        let after = (self.after as f64 * factor).floor() as usize;
        (after >= 6 && after <= self.after).then_some(Self {
            after,
            edge_after: after / 6,
            ..*self
        })
    }
    pub(super) fn shorter_front(&self, factor: f64) -> Option<Self> {
        let before = (self.before as f64 * factor).floor() as usize;
        (before >= 6 && before <= self.before).then_some(Self {
            before,
            edge_before: before / 3,
            ..*self
        })
    }
    pub(super) fn weights(&self) -> Vec<f64> {
        (0..=self.before + self.after)
            .map(|j| {
                let r = if j < self.before {
                    j.min(self.edge_before) as f64 / self.edge_before as f64
                } else {
                    (self.before + self.after - j).min(self.edge_after) as f64
                        / self.edge_after as f64
                };
                0.5 - 0.5 * (PI * r).cos()
            })
            .collect()
    }
}
/// One window with its weights, made once: a dense curve reads the same six
/// windows at hundreds of frequencies.
pub(super) struct Aperture {
    window: ReadWindow,
    weights: Vec<f64>,
    /// Sum, power and length of the weights, for the floor of this window.
    size: (f64, f64, usize),
}
impl From<ReadWindow> for Aperture {
    fn from(window: ReadWindow) -> Self {
        let weights = window.weights();
        let size = LinearRecord::size(&weights);
        Self {
            window,
            weights,
            size,
        }
    }
}
/// The long window and the shorter ones a settled response must agree with.
pub(super) struct Apertures {
    pub(super) long: Aperture,
    short: [Aperture; 5],
}
pub(super) struct LinearRecord {
    raw: Vec<f64>,
    unit: Vec<f64>,
    before: usize,
    fs: f64,
    limit: f64,
    tolerance: f64,
    /// The excitation and quiet output, once known: the floor of each window.
    pub(super) floor: Option<std::sync::Arc<super::leakage::OrderFloor>>,
    /// Per FFT bin, the most the missing bins can add to a reading; None when
    /// nothing is missing.
    pub(super) gap: Option<Vec<f64>>,
}
impl LinearRecord {
    /// Whether missing bins could move a reading of size `x` at `hz` by more
    /// than the allowed error.
    fn gapped(&self, hz: f64, x: f64) -> bool {
        self.gap.as_ref().is_some_and(|g| {
            let i = (hz * g.len() as f64 / self.fs).round() as usize;
            (i.saturating_sub(1)..=i + 1)
                .filter_map(|i| g.get(i))
                .any(|&e| e > super::sweep_gaps::LINEAR_ERROR * x)
        })
    }
    pub(super) fn from_spectrum(
        h: &[Complex<f64>],
        before: usize,
        fs: f64,
        limit: f64,
        tolerance: f64,
    ) -> Option<Self> {
        let n = h.len();
        let window = ReadWindow::long(n, before)?;
        let mut planner = FftPlanner::<f64>::new();
        let inverse = planner.plan_fft_inverse(n);
        let forward = planner.plan_fft_forward(n);
        let mut cep = vec![Complex::default(); n];
        let mut measured = Vec::new();
        for i in 0..=n / 2 {
            let f = i as f64 * fs / n as f64;
            let w = Separated::band_weight(f, limit);
            let floor = w.max(1e-6);
            cep[i].re = floor.ln();
            if i > 0 && i < n / 2 {
                cep[n - i].re = cep[i].re;
            }
            if w > 0. {
                measured.push((i, h[i] / w));
            }
        }
        let (first, low) = *measured.first()?;
        let (last, high) = *measured.last()?;
        if crate::measure_cancel::cancelled() {
            return None;
        }
        inverse.process(&mut cep);
        for (i, c) in cep.iter_mut().enumerate() {
            *c = Complex::new(
                c.re / n as f64
                    * if i == 0 || i == n / 2 {
                        1.
                    } else if i < n / 2 {
                        2.
                    } else {
                        0.
                    },
                0.,
            );
        }
        if crate::measure_cancel::cancelled() {
            return None;
        }
        forward.process(&mut cep);
        let mut unit = cep.into_iter().map(|z| z.exp()).collect::<Vec<_>>();
        let mut raw = vec![Complex::default(); n];
        for i in 0..=n / 2 {
            let v = if i < first {
                low
            } else if i > last {
                high
            } else {
                let w = Separated::band_weight(i as f64 * fs / n as f64, limit);
                if w <= 0. {
                    return None;
                }
                h[i] / w
            };
            raw[i] = v * unit[i];
            if i > 0 && i < n / 2 {
                raw[n - i] = raw[i].conj();
                unit[n - i] = unit[i].conj();
            }
        }
        // Hermitian real endpoints; extrapolated samples are never reportable.
        raw[0].im = 0.;
        raw[n / 2].im = 0.;
        unit[0].im = 0.;
        unit[n / 2].im = 0.;
        if crate::measure_cancel::cancelled() {
            return None;
        }
        inverse.process(&mut raw);
        if crate::measure_cancel::cancelled() {
            return None;
        }
        inverse.process(&mut unit);
        let cut = |a: &[Complex<f64>]| {
            (0..=window.before + window.after)
                .map(|j| a[(j + n - before) % n].re / n as f64)
                .collect::<Vec<_>>()
        };
        Some(Self {
            raw: cut(&raw),
            unit: cut(&unit),
            before,
            fs,
            limit,
            tolerance,
            floor: None,
            gap: None,
        })
    }
    #[cfg(test)]
    pub(super) fn identity_for_test(fs: f64) -> Self {
        let before = 4096;
        let after = (super::RESPONSE_FRAMES as f64 * 0.45).floor() as usize;
        let mut raw = vec![0.; before + after + 1];
        raw[before] = 1.;
        raw[before + 4] = 0.04;
        Self {
            unit: raw.clone(),
            raw,
            before,
            fs,
            limit: fs * 0.45,
            tolerance: 1e-12,
            floor: None,
            gap: None,
        }
    }
    pub(super) fn long(&self) -> Option<ReadWindow> {
        ReadWindow::long(super::RESPONSE_FRAMES as usize, self.before)
    }
    pub(super) fn window(&self) -> Option<Aperture> {
        self.long().map(Aperture::from)
    }
    pub(super) fn apertures(&self) -> Option<Apertures> {
        let win = self.long()?;
        let short = [
            win.shorter_tail(0.25)?,
            win.shorter_tail(0.5)?,
            win.shorter_tail(std::f64::consts::FRAC_1_SQRT_2)?,
            win.shorter_front(0.5)?,
            win.shorter_front(std::f64::consts::FRAC_1_SQRT_2)?,
        ];
        Some(Apertures {
            long: win.into(),
            short: short.map(Aperture::from),
        })
    }
    /// The size a reading through `weights` must exceed at `hz`: ten times the
    /// noise of this window and frequency, plus the fixed lines. Without the
    /// excitation, ten times the common bound.
    fn linear_limit(&self, window: (f64, f64, usize), hz: f64) -> f64 {
        self.floor
            .as_ref()
            .and_then(|f| f.limit(window, hz, hz, self.fs, self.limit))
            .unwrap_or(10. * self.tolerance)
    }
    fn size(weights: &[f64]) -> (f64, f64, usize) {
        let power = weights.iter().map(|w| w * w).sum();
        (weights.iter().sum(), power, weights.len())
    }
    fn sums(&self, aperture: &Aperture, hz: f64) -> Option<[Complex<f64>; 4]> {
        if !hz.is_finite()
            || hz < 20. - self.fs / super::RESPONSE_FRAMES as f64
            || hz > 0.96 * self.limit
        {
            return None;
        }
        let Aperture {
            window,
            weights,
            size,
        } = aperture;
        let omega = 2. * PI * hz / self.fs;
        let first = self.before.checked_sub(window.before)?;
        let step = Complex::from_polar(1., -omega);
        let mut e = Complex::from_polar(1., omega * window.before as f64);
        let mut x = Complex::<f64>::default();
        let mut u = x;
        let mut dx = x;
        let mut du = x;
        for (j, w) in weights.iter().copied().enumerate() {
            if j % 4096 == 0 && crate::measure_cancel::cancelled() {
                return None;
            }
            let k = j as isize - window.before as isize;
            if j % 256 == 0 {
                e = Complex::from_polar(1., -omega * k as f64);
            }
            let a = e * (self.raw[first + j] * w);
            let b = e * (self.unit[first + j] * w);
            x += a;
            u += b;
            let d = Complex::new(0., -(k as f64));
            dx += a * d;
            du += b * d;
            e *= step;
        }
        if !u.norm().is_finite()
            || u.norm() < 0.5
            || x.norm() <= self.linear_limit(*size, hz)
            || self.gapped(hz, x.norm())
        {
            return None;
        }
        Some([x, u, dx, du])
    }
    /// The response, and its group delay where that is a number.
    pub(super) fn read(&self, aperture: &Aperture, hz: f64) -> Option<(Complex<f64>, Option<f64>)> {
        let [x, u, dx, du] = self.sums(aperture, hz)?;
        let d = -(dx / x - du / u).im / self.fs;
        Some((x / u, d.is_finite().then_some(d)))
    }
    pub(super) fn at(&self, aperture: &Aperture, hz: f64) -> Option<Complex<f64>> {
        self.read(aperture, hz).map(|(h, _)| h)
    }
    /// Whether every shorter window reads the same level at `hz`; None where the
    /// long one reads nothing. A frequency outside the band says nothing against it.
    pub(super) fn agrees(&self, windows: &Apertures, hz: f64) -> Option<bool> {
        if hz < 20. || hz > 0.96 * self.limit {
            return Some(true);
        }
        let long = self.at(&windows.long, hz)?.norm();
        Some(windows.short.iter().all(|s| {
            self.at(s, hz)
                .is_some_and(|v| (20. * (long / v.norm()).log10()).abs() <= 0.05)
        }))
    }
    pub(super) fn resolved(
        &self,
        windows: &Apertures,
        hz: f64,
        neighbours: [f64; 2],
    ) -> Option<bool> {
        for f in [neighbours[0], hz, neighbours[1]] {
            if !self.agrees(windows, f)? {
                return Some(false);
            }
        }
        Some(true)
    }
    // FFT and derivative are exactly the same signed weighted sums at grid frequencies.
    // O(N log N), not N x aperture DTFTs.
    pub(super) fn grid(&self, n: usize) -> Option<Vec<Read>> {
        let Aperture {
            window: win,
            weights,
            size,
        } = self.window()?;
        let mut arrays: [Vec<Complex<f64>>; 4] =
            std::array::from_fn(|_| vec![Complex::default(); n]);
        for (j, w) in weights.iter().copied().enumerate() {
            if j % 4096 == 0 && crate::measure_cancel::cancelled() {
                return None;
            }
            let k = j as isize - win.before as isize;
            let i = k.rem_euclid(n as isize) as usize;
            let a = self.raw[j] * w;
            let b = self.unit[j] * w;
            arrays[0][i].re = a;
            arrays[1][i].re = b;
            arrays[2][i].im = -(k as f64) * a;
            arrays[3][i].im = -(k as f64) * b;
        }
        let plan = FftPlanner::<f64>::new().plan_fft_forward(n);
        for a in &mut arrays {
            if crate::measure_cancel::cancelled() {
                return None;
            }
            plan.process(a);
        }
        Some(
            (0..=n / 2)
                .map(|i| {
                    let hz = i as f64 * self.fs / n as f64;
                    let [x, u, dx, du] = arrays.each_ref().map(|a| a[i]);
                    if hz < 20. - self.fs / super::RESPONSE_FRAMES as f64
                        || hz > 0.96 * self.limit
                        || u.norm() < 0.5
                        || x.norm() <= self.linear_limit(size, hz)
                        || self.gapped(hz, x.norm())
                    {
                        return None;
                    }
                    let h = x / u;
                    let d = -(dx / x - du / u).im / self.fs;
                    [h.re, h.im, d]
                        .into_iter()
                        .all(f64::is_finite)
                        .then_some((h, d))
                })
                .collect(),
        )
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn causal_identity_and_grid_agree_at_193_frequencies() {
        let n = super::super::RESPONSE_FRAMES as usize;
        for fs in [44100_f64, 48000., 88200., 96000., 176400., 192000.] {
            let limit = 0.45 * fs;
            let before = (0.42 * (n - 1) as f64 / (limit / 10.).ln() * 2_f64.ln()).floor() as usize;
            let mut spectrum = vec![Complex::default(); n];
            for i in 1..n / 2 {
                let x = Separated::band_weight(i as f64 * fs / n as f64, limit);
                spectrum[i].re = x;
                spectrum[n - i].re = x;
            }
            let rec = LinearRecord::from_spectrum(&spectrum, before, fs, limit, 1e-12).unwrap();
            let window = rec.window().unwrap();
            let grid = rec.grid(n).unwrap();
            for j in 0..193 {
                let hz = 20. * (960_f64).powf(j as f64 / 192.);
                let i = (hz * n as f64 / fs).round() as usize;
                let f = i as f64 * fs / n as f64;
                let Some((g, d)) = grid[i] else {
                    continue;
                };
                let direct = rec.at(&window, f).unwrap();
                assert!((20. * (g.norm() / direct.norm()).log10()).abs() <= 1e-9);
                assert!((g.re - 1.).abs() <= 1e-9 && g.im.abs() <= 1e-9 && d.abs() * fs <= 1e-9);
            }
        }
    }
}
