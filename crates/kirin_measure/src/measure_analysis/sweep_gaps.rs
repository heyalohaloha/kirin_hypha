//! Bins the path removed (a deep notch, a steep filter) or whose phase could
//! not be told. They are kept as zero, and the largest size each may have had
//! is carried to every reading it can reach, so one missing bin does not take
//! the rest of the measurement with it.
use super::*;

/// Error a missing bin may cause in a linear response reading: 0.05 dB.
pub(super) const LINEAR_ERROR: f64 = 0.0058;

#[derive(Default)]
pub(super) struct Gaps {
    /// The size each missing bin is taken to have when a window is read
    /// through it (full FFT grid); empty when nothing is missing.
    bound: Vec<f64>,
    /// Sum of the sizes the missing bins were actually seen to have, per
    /// sample of the impulse response.
    noise: f64,
    /// What they can put into each order window, per output bin.
    orders: Vec<Vec<f64>>,
}

impl Gaps {
    pub(super) fn new(seen: &[f64], bound: Vec<f64>, orders: &[Vec<f64>]) -> Self {
        if bound.iter().all(|v| *v == 0.) {
            return Self::default();
        }
        let orders = orders.iter().map(|w| reach(&bound, w)).collect();
        let noise = seen.iter().sum::<f64>() / seen.len().max(1) as f64;
        Self {
            bound,
            noise,
            orders,
        }
    }

    /// Most they can add to one sample of an impulse response.
    pub(super) fn per_sample(&self) -> f64 {
        self.noise
    }

    /// What they can put into one order window around `output_hz`.
    pub(super) fn order_at(&self, order: usize, output_hz: f64, fs: f64) -> f64 {
        let Some(values) = self.orders.get(order - 1) else {
            return 0.;
        };
        let g = (output_hz * values.len() as f64 / fs).round() as usize;
        (g.saturating_sub(1)..=g + 1)
            .filter_map(|i| values.get(i))
            .fold(0., |a, &b| f64::max(a, b))
    }

    /// Per bin, what they can put into a reading through `window`.
    pub(super) fn through(&self, window: &[f64]) -> Option<Vec<f64>> {
        (!self.bound.is_empty()).then(|| reach(&self.bound, window))
    }
}

/// Sum over j of bound[j] * |W(i - j)| / n: the largest the missing bins can
/// add at bin i of a response read through the time window `window`.
fn reach(bound: &[f64], window: &[f64]) -> Vec<f64> {
    let n = bound.len();
    let mut planner = FftPlanner::<f64>::new();
    let forward = planner.plan_fft_forward(n);
    let mut w = vec![Complex::<f64>::default(); n];
    for (slot, v) in w.iter_mut().zip(window) {
        slot.re = *v;
    }
    forward.process(&mut w);
    // Only the size counts: the missing phases are unknown.
    for v in &mut w {
        *v = Complex::new(v.norm(), 0.);
    }
    forward.process(&mut w);
    let mut b: Vec<_> = bound.iter().map(|&v| Complex::new(v, 0.)).collect();
    forward.process(&mut b);
    for (a, k) in b.iter_mut().zip(&w) {
        *a *= k;
    }
    planner.plan_fft_inverse(n).process(&mut b);
    let scale = (n as f64).powi(2);
    b.iter().map(|v| (v.re / scale).max(0.)).collect()
}

/// Runs of missing bins below Nyquist, as inclusive index ranges.
fn runs(bound: &[f64]) -> Vec<(usize, usize)> {
    let mut out: Vec<(usize, usize)> = Vec::new();
    for (i, _) in bound[..bound.len() / 2]
        .iter()
        .enumerate()
        .filter(|(_, v)| **v > 0.)
    {
        match out.last_mut() {
            Some((_, end)) if *end + 1 == i => *end = i,
            _ => out.push((i, i)),
        }
    }
    out
}

/// What a window reads through a missing bin. The bin was filled with zero, so
/// the step to its readable neighbours rings whether or not the path really
/// removed it, and that ringing must not pass for distortion.
pub(super) fn edges(h: &[Complex<f64>], bound: &[f64]) -> Vec<f64> {
    let n = bound.len();
    let mut out = bound.to_vec();
    for (a, b) in runs(bound) {
        let beside = f64::max(h[a.saturating_sub(1)].norm(), h[(b + 1).min(n / 2)].norm());
        for i in a..=b {
            out[i] = out[i].max(beside);
            out[(n - i) % n] = out[i];
        }
    }
    out
}

/// The response the tail witness is shown. One or two missing bins are less
/// than the record can resolve, and would only deform the witness's own band
/// filter; anything wider stays unobserved.
pub(super) fn witness_input(h: &[Complex<f64>], bound: &[f64]) -> (Vec<Complex<f64>>, Vec<bool>) {
    let n = h.len();
    let mut seen = h.to_vec();
    let mut mask: Vec<_> = h.iter().map(|z| z.norm() > 0.).collect();
    for (a, b) in runs(bound) {
        if b - a >= 2 || a == 0 || b + 1 >= n / 2 || !mask[a - 1] || !mask[b + 1] {
            continue;
        }
        for i in a..=b {
            let t = (i - a + 1) as f64 / (b - a + 2) as f64;
            let v = h[a - 1] * (1. - t) + h[b + 1] * t;
            (seen[i], seen[n - i]) = (v, v.conj());
            (mask[i], mask[n - i]) = (true, true);
        }
    }
    (seen, mask)
}

impl Separated {
    /// Bound what the missing bins can put into every window that is read.
    pub(super) fn carry_gaps(&mut self, seen: &[f64], bound: Vec<f64>) {
        let orders: Vec<_> = (1..=MAX_ORDER).map(|k| self.weights(k)).collect();
        let gaps = Gaps::new(seen, bound, &orders);
        if let Some(record) = &mut self.record {
            let window = record.long().map(|w| w.weights());
            record.gap = window.and_then(|w| gaps.through(&w));
        }
        self.tolerance += gaps.per_sample();
        self.gaps = std::sync::Arc::new(gaps);
    }
}
