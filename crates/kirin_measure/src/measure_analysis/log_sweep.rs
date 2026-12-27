//! Non-RT log-sweep analysis. Only already qualified, delay-aligned
//! responses enter. Sections are never copied from the excitation or a
//! synthetic "known good" signal. Only the common output band is measured.
use super::{
    Complex, FftPlanner, QualifiedSweepObservation as Take, ResponseBin, PI, RESPONSE_FRAMES,
    RESPONSE_SWEEP_RATE_FRACTION, RESPONSE_SWEEP_START_HZ,
};
use crate::measure_offline::{
    decay,
    harmonics::{repeatability_within, Level, Repeatability},
    time_response,
};
pub const FREQ: [f64; 31] = [
    20., 25., 31.5, 40., 50., 63., 80., 100., 125., 160., 200., 250., 315., 400., 500., 630., 800.,
    1000., 1250., 1600., 2000., 2500., 3150., 4000., 5000., 6300., 8000., 10000., 12500., 16000.,
    20000.,
];
#[path = "sweep_leakage.rs"]
mod leakage;
pub use leakage::Outside;
#[path = "sweep_local.rs"]
pub(crate) mod local;
#[path = "sweep_gaps.rs"]
mod sweep_gaps;
#[path = "sweep_lines.rs"]
mod sweep_lines;
pub(crate) use sweep_lines::QuietLines;
#[path = "sweep_orders.rs"]
mod sweep_orders;
use sweep_orders::all_orders_below_floor;
#[path = "sweep_waterfall.rs"]
mod waterfall;
pub use waterfall::Waterfall;
#[path = "sweep_window.rs"]
mod sweep_window;
use sweep_window::LinearRecord;
#[path = "sweep_added.rs"]
pub mod added;
#[path = "dense_sweep.rs"]
pub mod dense;
#[path = "sweep_linear.rs"]
mod linear;
#[path = "sweep_tail_witness.rs"]
pub(crate) mod tail_witness;
/// Times the random noise an order must exceed. With three takes that must
/// also agree, three keeps false readings under 0.1 %.
const NOISE_MARGIN: f64 = 3.;
/// The same when two takes carry the same noise: one reading in about 280 then
/// crosses three times the noise in several per cent of measurements.
const SAME_NOISE_MARGIN: f64 = 4.;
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
    record: Option<LinearRecord>,
    trace_linear: Vec<f64>,
    orders: Vec<Vec<f64>>,
    // Actual independent noise bound after the same inverse operator.
    tolerance: f64,
    tail_native: Vec<Option<bool>>,
    tail_dense: Vec<Option<bool>>,
    tail_added: Vec<Option<bool>>,
    // What an order window can resolve, once the excitation is known.
    reference_floor: Option<std::sync::Arc<leakage::OrderFloor>>,
    body: Option<local::Body>,
    // Bins the path removed: kept as zero, and bounded in every reading.
    gaps: std::sync::Arc<sweep_gaps::Gaps>,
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
    if crate::measure_cancel::cancelled() {
        return None;
    }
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
        let mut bound = vec![0.; n];
        for (i, bin) in take.bins().iter().enumerate() {
            let f = bin.hz;
            if f <= f0 || f >= limit {
                continue;
            }
            // A bin that cannot be read is never filled: it stays zero, and
            // the largest size it may have had is carried to the readings.
            if let Some(z) = gain(bin) {
                h[i] = z;
                h[n - i] = z.conj();
            } else {
                let seen = bin.gain_db.map_or(0., |db| 10_f64.powf(db / 20.));
                bound[i] = f64::max(seen, 10. * inv_floor);
                bound[n - i] = bound[i];
            }
        }
        if h.iter().all(|z| z.norm() == 0.) {
            return None;
        }
        let (seen, mask) = sweep_gaps::witness_input(&h, &bound);
        // Evaluate only the ordinary report points and exact dense centers.
        // Thousands of internal native FFT bins are not report points.
        let df = fs / n as f64;
        let indexes = FREQ.map(|f| (f / df).round() as usize);
        let mut freqs: Vec<_> = indexes.iter().map(|&k| k as f64 * df).collect();
        freqs.extend((0..dense::DENSE_COUNT).map(dense::center));
        let mut witnessed = tail_witness::flags(&seen, &mask, fs, &freqs);
        let tail_dense = witnessed.split_off(FREQ.len());
        let mut tail_native = vec![None; n / 2 + 1];
        for (k, v) in indexes.into_iter().zip(witnessed) {
            if let Some(dest) = tail_native.get_mut(k) {
                *dest = Some(v.unwrap_or(true));
            }
        }
        let tail_added = added::witness(&seen, &mask, fs);
        let edge = sweep_gaps::edges(&h, &bound);
        for (i, z) in h.iter_mut().enumerate() {
            let f = i.min(n - i) as f64 * fs / n as f64;
            *z *= Self::band_weight(f, limit);
        }
        let mut parts = Self {
            owner: take.ticket,
            receipt: take.capture_id,
            reference: take.source_digest,
            basis: take.basis,
            fs,
            limit,
            linear: Vec::new(),
            record: None,
            trace_linear: Vec::new(),
            orders: Vec::new(),
            tolerance: inv_floor,
            tail_native,
            tail_dense,
            tail_added,
            body: take.aligned.clone(),
            reference_floor: None,
            gaps: Default::default(),
        }
        .cut(h)?;
        parts.carry_gaps(&bound, edge);
        Some(parts)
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
    fn rows(&self, margin: f64, read: &local::Readings) -> Option<Vec<[Option<Level>; 4]>> {
        let first = Self::tapered(&self.linear);
        let mut out = Vec::with_capacity(FREQ.len());
        for (hz, readings) in FREQ.into_iter().zip(read) {
            let mut row = [None; 4];
            if hz < self.fs * 0.5 {
                let carrier = first
                    .iter()
                    .enumerate()
                    .map(|(i, x)| Complex::from_polar(*x, -2. * PI * hz * i as f64 / self.fs))
                    .sum::<Complex<f64>>()
                    .norm();
                let record = self.record.as_ref()?;
                let win = record.window()?;
                // The fundamental divides every order, so it keeps ten times
                // the noise; an order is read above three times it.
                let least = 10. * (self.tolerance_at(1, hz) + self.gaps.order_at(1, hz, self.fs))
                    + self.fixed_at(1, hz);
                let corrected = record.at(&win, hz).map(|v| v.norm());
                if corrected.is_some_and(|v| v > least) && carrier > least {
                    for (k, reading) in (2..=MAX_ORDER).zip(readings) {
                        let output = hz * k as f64;
                        let Some(v) = *reading else {
                            row[k - 2] = Some(Level::OutOfRange);
                            continue;
                        };
                        // Above the analysed band a harmonic is not shown.
                        if output >= leakage::top_hz(self.fs, self.limit) {
                            row[k - 2] = Some(Level::OutOfRange);
                            continue;
                        }
                        let own = margin * self.tolerance_at(k, output) + self.fixed_at(k, output);
                        let gap = self.gaps.order_at(k, output, self.fs);
                        // Missing bins that could hide more than the floor
                        // leave this order unread, never "below the floor".
                        if gap > own {
                            continue;
                        }
                        row[k - 2] = Some(if v.nothing() || carrier * v.ratio <= own + gap {
                            Level::BelowFloor
                        } else if v.holds() {
                            Level::ObservedDb(20. * v.ratio.log10())
                        } else {
                            Level::OutOfRange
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
    /// The latest accepted linear impulse, with its independent floor.
    pub fn waterfall(&self) -> Option<Waterfall> {
        let window = time_response::impulse_response(
            &self.linear,
            self.fs,
            (self.fs * 0.001).ceil() as usize,
        )
        .ok()?;
        let peak = window.peak_sample.round() as usize;
        if peak.abs_diff(self.linear.len() / 2) > self.linear.len() / 4 {
            return None;
        }
        let base = self.linear.len();
        let flat = self.flat_record(peak);
        let local = waterfall::Local {
            limit: &|w: &[f64], lo, hi| self.local_limit(w, lo, hi),
            ideal: flat.as_deref(),
        };
        let (record, t) = (&self.trace_linear, self.tolerance);
        waterfall::over_what_is_heard_with(record, base, self.fs, peak, t, local)
            .map(|(_, rows)| rows)
    }
    pub fn aligned_trace(&self) -> Option<MeasuredTrace> {
        let n = self.trace_linear.len();
        let midpoint = self.linear.len() / 2;
        let window = time_response::impulse_response(
            &self.trace_linear,
            self.fs,
            (self.fs * 0.001).ceil() as usize,
        )
        .ok()?;
        let peak = window.peak_sample.round() as usize;
        if peak.abs_diff(midpoint) > self.linear.len() / 4 {
            return None;
        }
        let amp = self.trace_linear[peak].abs();
        if amp <= 10. * self.tolerance {
            return None;
        }
        let floor_db = 20. * (self.tolerance / amp).log10();
        let tail = decay::energy_decay(&self.trace_linear, peak, self.fs, Some(floor_db)).ok();
        // At most one actual sample in each bucket, never interpolation or
        // a smoothed peak. Keep the exact measured peak in the centre.
        let mut out = Vec::new();
        for offset in -16i32..16 {
            let extent = if offset < 0 { midpoint } else { n - midpoint };
            let distance = ((extent / 3) as f64)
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
                Some(*self.trace_linear.get(j)?),
                db,
                window.envelope.get(j).copied(),
            ]);
        }
        // Only the observed linear section from the measured arrival.
        // No harmonics, extension, assumed room tail, or extrapolated RT60.
        let flat = self.flat_record(peak);
        let bands = self.decay_bands(peak, flat.as_deref());
        // The offline detector already requires the observed tail to stay
        // below -60 dB for the full hold. Do not infer it from decay bands
        // or report a threshold at or below the inverse noise bound.
        let pre_peak_energy_fraction = self
            .pre_peak_added(peak)
            .filter(|_| peak > 0 && peak + 1 < n);
        let decay_seconds = window.decay_seconds.filter(|s| {
            s.is_finite()
                && *s > 0.
                && amp * 0.001 > self.tolerance
                && *s * self.fs + window.peak_sample < n as f64
        });
        let decay_seconds = decay_seconds.and_then(|s| self.path_decay(s, flat.as_deref()));
        Some(MeasuredTrace {
            samples: out,
            bands,
            pre_peak_energy_fraction,
            decay_seconds,
        })
    }
}
pub fn repeated_orders(sections: &[Separated; 3]) -> Option<Vec<[Repeatability; 4]>> {
    repeated_orders_with_floor(sections).map(|r| r.rows)
}

pub struct RepeatedOrders {
    pub rows: Vec<[Repeatability; 4]>,
    pub all_in_band_below_floor: bool,
}

pub fn repeated_orders_with_floor(sections: &[Separated; 3]) -> Option<RepeatedOrders> {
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
    let margin = Separated::margin_for(sections);
    let [x, y, z] = sections.each_ref().map(|s| s.body.as_ref());
    let read = local::read([x?, y?, z?], first.fs);
    let a = sections[0].rows(margin, &read[0])?;
    let b = sections[1].rows(margin, &read[1])?;
    let c = sections[2].rows(margin, &read[2])?;
    Some(RepeatedOrders {
        all_in_band_below_floor: all_orders_below_floor(
            [&a, &b, &c],
            first.fs,
            first.limit,
            |order, output| {
                let i = FREQ.iter().position(|hz| hz * order as f64 == output);
                i.is_some_and(|i| read[0][i][order - 2].is_some())
            },
        ),
        rows: leakage::coherent_only(
            &read,
            [&a, &b, &c],
            (0..FREQ.len())
                .map(|i| {
                    std::array::from_fn(|k| {
                        repeatability_within([a[i][k], b[i][k], c[i][k]], local::AGREEMENT_DB)
                    })
                })
                .collect(),
        ),
    })
}

#[cfg(test)]
#[path = "log_sweep_floor_tests.rs"]
mod floor_tests;

#[cfg(test)]
#[path = "log_sweep_truth_tests.rs"]
mod truth_tests;

#[cfg(test)]
#[path = "sweep_gaps_tests.rs"]
mod gap_tests;

#[cfg(test)]
#[path = "sweep_prepeak_tests.rs"]
mod prepeak_tests;
