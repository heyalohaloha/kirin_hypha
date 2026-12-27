//! Non-RT: supplementary H1 and magnitude-squared coherence from three
//! independent returns of the SAME seeded 4 s pink probe. This is NOT the
//! qualified sweep transfer function or evidence of the ambient noise floor.
use super::{Complex, FftPlanner, MeasureTicket, NonZeroU64, ResponseError, TAU};
#[path = "pink_lpm.rs"]
mod lpm;

#[derive(Clone, Copy)]
pub struct PinkInput<'a> {
    pub ticket: MeasureTicket,
    pub capture: NonZeroU64,
    pub pre: &'a [f32],
    pub post: &'a [f32],
    /// Only the integral delay was already trimmed by the receipt verifier.
    pub lag_samples: f64,
}

pub struct PinkBin {
    pub hz: u32,
    pub coherence: Option<f64>,
    /// ALIGNED only. No scalar response for unobserved or incoherent bins.
    pub h1: Option<(f64, f64)>,
}
pub struct PinkResponse {
    pub ticket: MeasureTicket,
    pub capture: [NonZeroU64; 3],
    pub bins: Box<[PinkBin]>,
    pub display: Box<[PinkCurve]>,
}
#[derive(Clone, Copy)]
pub struct PinkCurve {
    pub hz: f64,
    pub point: PinkDirect,
}
#[derive(Clone, Copy)]
pub struct PinkDirect {
    pub coherence: Option<f64>,
    pub h1: Option<(f64, f64)>,
    pub gain_range: Option<(f64, f64)>,
    pub phase_stable: bool,
    pub uncertain: bool,
    pub resolution_insufficient: bool,
}
impl PinkResponse {
    pub fn display_point(&self, hz: f64) -> Option<PinkDirect> {
        self.display.iter().find(|v| v.hz == hz).map(|v| v.point)
    }
}
impl PinkResponse {
    pub fn summary(&self) -> Option<(f64, u32, u32)> {
        let mut first: Option<f64> = None;
        let (mut low, mut missing) = (0u32, 0u32);
        for b in self.bins.iter() {
            match b.coherence {
                None => missing += 1,
                Some(x) => {
                    first = Some(first.map_or(x, |v| v.min(x)));
                    if b.h1.is_none() {
                        low += 1;
                    }
                }
            }
        }
        Some((first?, low, missing))
    }
}

/// A one-second periodic Hann aperture, 50% overlap, seven observations per
/// return. All estimates are evaluated on actual 1 Hz bins. Reusing one FFT of
/// each entire take would give a misleading gamma² = 1 for nonlinear returns
/// of the same deterministic input. No zero padding, no invented signal floor.
pub fn pink_response(takes: [PinkInput<'_>; 3], rate: u32) -> Result<PinkResponse, ResponseError> {
    let invalid = ResponseError::Invalid;
    let n = rate as usize;
    if !(8000..=384000).contains(&rate) || !n.is_multiple_of(2) {
        return Err(invalid);
    }
    let first = takes[0];
    let ids = takes.map(|x| x.capture);
    if ids[0] == ids[1] || ids[1] == ids[2] || ids[0] == ids[2] {
        return Err(invalid);
    }
    let (mut lo, mut hi) = (f64::INFINITY, f64::NEG_INFINITY);
    for t in takes {
        if t.ticket != first.ticket
            || t.pre.len() != n * 4
            || t.post.len() != n * 4
            || t.pre != first.pre
            || t.pre.iter().chain(t.post).any(|x| !x.is_finite())
            || !t.lag_samples.is_finite()
            || t.lag_samples < 0.
            || t.lag_samples >= 2. * f64::from(rate)
        {
            return Err(invalid);
        }
        lo = lo.min(t.lag_samples);
        hi = hi.max(t.lag_samples);
    }
    // Each take is read at its own arrival; coherence shows what flutter costs.
    if hi - lo > crate::measure_probe_delay::same_path_samples(rate) {
        return Err(invalid);
    }
    let last = (n * 45 / 100).min(20000);
    let fft = FftPlanner::<f64>::new().plan_fft_forward(n);
    let mut scratch = vec![Complex::default(); fft.get_inplace_scratch_len()];
    let window: Vec<_> = (0..n)
        .map(|j| 0.5 - 0.5 * (TAU * j as f64 / n as f64).cos())
        .collect();
    let mut analyse = |x: &[f32], data: &mut [Complex<f64>]| {
        for ((dest, &v), &w) in data.iter_mut().zip(x).zip(&window) {
            *dest = Complex::new(f64::from(v) * w, 0.);
        }
        fft.process_with_scratch(data, &mut scratch);
    };
    let mut x = vec![Complex::default(); n];
    let mut y = vec![Complex::default(); n];
    let mut sums = vec![(0., 0., Complex::<f64>::default()); last + 1];
    for j in 0..7 {
        let pos = j * n / 2;
        analyse(&first.pre[pos..pos + n], &mut x);
        for t in takes {
            analyse(&t.post[pos..pos + n], &mut y);
            let angle = TAU * crate::measure_probe_delay::split_lag(t.lag_samples).1 / n as f64;
            for k in 20..=last {
                let (xx, yy, xy) = &mut sums[k];
                *xx += x[k].norm_sqr();
                *yy += y[k].norm_sqr();
                *xy += x[k].conj() * y[k] * Complex::from_polar(1., angle * k as f64);
            }
        }
    }
    let mut bins = Vec::with_capacity(last - 19);
    for (k, (xx, yy, xy)) in sums.into_iter().enumerate().skip(20) {
        let mut bin = PinkBin {
            hz: k as u32,
            coherence: None,
            h1: None,
        };
        if xx > 0. && yy > 0. {
            let gamma = (xy.norm() / xx.sqrt() / yy.sqrt()).powi(2);
            if !gamma.is_finite() || gamma > 1. + 64. * f64::EPSILON {
                return Err(invalid);
            }
            bin.coherence = Some(gamma.min(1.));
            // Exactly 0.9 may round one step below it.
            if gamma >= 0.9_f64.next_down() {
                let h = xy / xx;
                if !h.re.is_finite() || !h.im.is_finite() {
                    return Err(invalid);
                }
                bin.h1 = Some((h.re, h.im));
            }
        }
        bins.push(bin);
    }
    // LPM values for display coordinates only. Existing one-second H1
    // coherence remains observed independently; no causal model is needed.
    let x4 = lpm::spectrum(first.pre).ok_or(invalid)?;
    let y4 = takes.map(|t| lpm::spectrum(t.post));
    let tail_reference = lpm::TailReference::new(first.pre, rate).ok_or(invalid)?;
    let tails = takes.map(|t| tail_reference.read(t.post));
    let estimate = |hz: f64, coherence: Option<f64>| -> PinkDirect {
        let mut out = PinkDirect {
            coherence,
            h1: None,
            gain_range: None,
            phase_stable: false,
            uncertain: true,
            resolution_insufficient: false,
        };
        let mut h = [Complex::<f64>::default(); 3];
        let mut sigma = [0.; 3];
        let mut db = [0.; 3];
        for i in 0..3 {
            let (Some(y), Some(tail)) = (&y4[i], tails[i]) else {
                return out;
            };
            let Some(v) = lpm::point(&x4, y, hz, tail) else {
                out.resolution_insufficient =
                    lpm::point_raw(&x4, y, hz).is_some_and(|v| v.n < 6 || tail > -25.);
                return out;
            };
            let correction =
                TAU * crate::measure_probe_delay::split_lag(takes[i].lag_samples).1 * hz / n as f64;
            h[i] = v.h * Complex::from_polar(1., correction);
            let m = h[i].norm();
            if m <= 0. {
                return out;
            }
            db[i] = 20. * m.log10();
            sigma[i] = 8.686 * v.sigma / m;
        }
        let lo = db.into_iter().fold(f64::INFINITY, f64::min);
        let hi = db.into_iter().fold(f64::NEG_INFINITY, f64::max);
        let smax = sigma.into_iter().fold(0_f64, f64::max);
        let width = hi - lo;
        let phases = h.map(|v| v.arg());
        let phase_sigma = smax / 8.686;
        let phase_width = (0..3)
            .flat_map(|i| {
                (i + 1..3).map(move |j| {
                    let d = phases[i] - phases[j];
                    d.sin().atan2(d.cos()).abs()
                })
            })
            .fold(0., f64::max);
        out.phase_stable = phase_width <= 1_f64.to_radians() + 5. * phase_sigma
            && phase_width + 3.3 * phase_sigma <= 5_f64.to_radians();
        if width > 0.1 + 5. * smax {
            out.gain_range = Some((lo, hi));
            out.uncertain = false;
        } else if width + 3.3 * smax <= 0.5 {
            let z = h.into_iter().sum::<Complex<f64>>() / 3.;
            out.h1 = Some((z.re, z.im));
            out.uncertain = false;
        }
        out
    };
    let gamma_at = |hz: f64| -> Option<f64> {
        if hz > last as f64 {
            return None;
        }
        let a = bins.get(hz.floor() as usize - 20)?.coherence?;
        let b = bins.get(hz.ceil() as usize - 20)?.coherence?;
        Some(a.min(b))
    };
    // PINK is exactly 31 display frequencies. The SWEEP curve
    // owns between-point detail; no new ABI transport or extra dense curve.
    let mut display_values = Vec::with_capacity(31);
    for &hz in super::log_sweep::FREQ.iter() {
        if hz <= last as f64 {
            display_values.push(PinkCurve {
                hz,
                point: estimate(hz, gamma_at(hz)),
            });
        }
    }
    Ok(PinkResponse {
        ticket: first.ticket,
        capture: ids,
        bins: bins.into_boxed_slice(),
        display: display_values.into_boxed_slice(),
    })
}

#[cfg(test)]
#[path = "pink_temporal_tests.rs"]
mod temporal_tests;
