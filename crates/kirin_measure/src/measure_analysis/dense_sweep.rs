//! Direct DTFT of the SAME finite measured window and normalization kernel.
//! No sampled-curve interpolation and no extra captured samples.
use super::{Take, RESPONSE_FRAMES};
use crate::measure_probe_response::{pink::PinkResponse, RepeatedGain};
pub const DENSE_COUNT: usize = 241;
pub const MIN_HZ: f64 = 20.;
pub const MAX_HZ: f64 = 20000.;
#[derive(Clone, Copy, Debug, Default)]
pub struct DensePoint {
    pub nominal_hz: f64,
    pub lo_hz: f64,
    pub hi_hz: f64,
    pub count: u32,
    pub observed_hz: Option<f64>,
    pub gain_db: Option<f64>,
    pub phase_aligned: Option<f64>,
    pub delay_seconds: Option<f64>,
    pub coherence: Option<f64>,
    pub low_resolution: bool,
    pub tail_cut: bool,
}
#[derive(Clone, Copy, Default)]
pub(in crate::measure_probe_response) struct DirectPoint {
    gain: Option<f64>,
    phase: Option<f64>,
    delay: Option<f64>,
    low: bool,
    tail_cut: bool,
}
/// The highest frequency the sweep's record is read at.
pub(super) fn top_hz(limit: f64) -> f64 {
    0.96 * limit
}
/// Widest spread, over the shorter arc, of three phases in radians.
pub fn phase_width(phases: [f64; 3]) -> f64 {
    let [a, b, c] = phases;
    let wrap = |v: f64| v.sin().atan2(v.cos());
    let (b, c) = (wrap(b - a), wrap(c - a));
    b.max(c).max(0.) - b.min(c).min(0.)
}
pub fn center(i: usize) -> f64 {
    if i == 0 {
        MIN_HZ
    } else if i + 1 == DENSE_COUNT {
        MAX_HZ
    } else {
        MIN_HZ * (MAX_HZ / MIN_HZ).powf(i as f64 / (DENSE_COUNT - 1) as f64)
    }
}
/// The single owning window/normalization is in sweep_window.rs.
pub(super) fn from_record(
    record: &super::LinearRecord,
    bins: &[super::ResponseBin],
    fs: f64,
    tail: &[Option<bool>],
) -> Vec<DirectPoint> {
    let Some(windows) = record.apertures() else {
        return vec![DirectPoint::default(); DENSE_COUNT];
    };
    // Each point also asks its two neighbours: judge every frequency once.
    let mut judged = [None; DENSE_COUNT];
    let mut agrees = |i: usize| {
        *judged[i].get_or_insert_with(|| record.agrees(&windows, center(i)) == Some(true))
    };
    let df = fs / f64::from(RESPONSE_FRAMES);
    (0..DENSE_COUNT)
        .map(|i| {
            if crate::measure_cancel::cancelled() {
                return DirectPoint::default();
            }
            if tail.get(i) != Some(&Some(false)) {
                return DirectPoint {
                    tail_cut: true,
                    ..Default::default()
                };
            }
            let hz = center(i);
            let Some((h, Some(delay))) = record.read(&windows.long, hz) else {
                return DirectPoint::default();
            };
            let near = (hz / df).round() as usize;
            let Some(anchor) = bins.get(near).and_then(|b| b.phase_radians) else {
                return DirectPoint::default();
            };
            let phase = h.arg()
                + ((anchor - h.arg()) / std::f64::consts::TAU).round() * std::f64::consts::TAU;
            let low = ![i.saturating_sub(1), i, (i + 1).min(DENSE_COUNT - 1)]
                .into_iter()
                .all(&mut agrees);
            DirectPoint {
                gain: Some(20. * h.norm().log10()),
                phase: Some(phase),
                delay: Some(delay),
                low,
                tail_cut: false,
            }
        })
        .collect()
}
pub fn from_qualified(
    ticket: crate::measure_result_owner::MeasureTicket,
    takes: &[Take; 3],
    gains: &[RepeatedGain],
    rate: u32,
) -> Option<Vec<DensePoint>> {
    let n = RESPONSE_FRAMES as usize;
    if !(8000..=384000).contains(&rate)
        || gains.len() != n / 2 + 1
        || !super::super::same_sweep_repeats(ticket, takes.each_ref())
        || takes[0].rate != rate
        || takes.iter().any(|t| t.dense.len() != DENSE_COUNT)
    {
        return None;
    }
    let mut out = Vec::with_capacity(DENSE_COUNT);
    for i in 0..DENSE_COUNT {
        let hz = center(i);
        let lo = if i == 0 {
            MIN_HZ
        } else {
            (center(i - 1) * hz).sqrt()
        };
        let hi = if i + 1 == DENSE_COUNT {
            MAX_HZ
        } else {
            (center(i + 1) * hz).sqrt()
        };
        let mut p = DensePoint {
            nominal_hz: hz,
            lo_hz: lo,
            hi_hz: hi,
            ..Default::default()
        };
        let v = takes.each_ref().map(|t| t.dense[i]);
        if v.iter().any(|x| x.tail_cut) {
            p.tail_cut = true;
            out.push(p);
            continue;
        }
        let [Some(a), Some(b), Some(c)] = v.map(|x| x.gain) else {
            out.push(p);
            continue;
        };
        let low = a.min(b).min(c);
        let high = a.max(b).max(c);
        if high - low + super::super::subtraction_roundoff(low, high, 0.01) >= 0.01 {
            out.push(p);
            continue;
        }
        let [Some(a_phase), Some(b_phase), Some(c_phase)] = v.map(|x| x.phase) else {
            out.push(p);
            continue;
        };
        let wrap = |d: f64| d.sin().atan2(d.cos());
        let rb = wrap(b_phase - a_phase);
        let rc = wrap(c_phase - a_phase);
        if phase_width([a_phase, b_phase, c_phase]) > 0.1_f64.to_radians() {
            out.push(p);
            continue;
        }
        let [Some(da), Some(db), Some(dc)] = v.map(|x| x.delay) else {
            out.push(p);
            continue;
        };
        let mut phases = [0., rb, rc];
        phases.sort_by(f64::total_cmp);
        let mut delays = [da, db, dc];
        delays.sort_by(f64::total_cmp);
        p.gain_db = Some((low + ((a - low) + (b - low) + (c - low)) / 3.).clamp(low, high));
        p.phase_aligned = Some(a_phase + phases[1]);
        p.delay_seconds = Some(delays[1]);
        p.observed_hz = Some(hz);
        p.count = 3;
        p.low_resolution = v.iter().any(|x| x.low);
        out.push(p);
    }
    Some(out)
}
pub fn apply_pink(points: &mut [DensePoint], pink: &PinkResponse) {
    for p in points {
        let lo = p.lo_hz.floor() as u32;
        let hi = p.hi_hz.ceil() as u32;
        let mut expected = lo;
        let mut worst = 1.0_f64;
        for b in pink.bins.iter().filter(|b| b.hz >= lo && b.hz <= hi) {
            if b.hz != expected {
                break;
            }
            let Some(v) = b.coherence.filter(|c| (0.9..=1.).contains(c)) else {
                break;
            };
            worst = worst.min(v);
            expected += 1;
        }
        if expected == hi + 1 && p.gain_db.is_some() {
            p.coherence = Some(worst);
        } else {
            p.count = 0;
            p.observed_hz = None;
            p.gain_db = None;
            p.phase_aligned = None;
            p.delay_seconds = None;
            p.coherence = None;
            p.low_resolution = false;
        }
    }
}
#[cfg(test)]
#[path = "dense_sweep_tests.rs"]
mod tests;
