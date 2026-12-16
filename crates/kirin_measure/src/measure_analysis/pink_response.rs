//! Non-RT: supplementary H1 and magnitude-squared coherence from three
//! independent returns of the SAME seeded 4 s pink probe. This is NOT the
//! qualified sweep transfer function or evidence of the ambient noise floor.
use super::{Complex, FftPlanner, MeasureTicket, NonZeroU64, ResponseError, TAU};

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
    if hi - lo >= 1. {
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
            let angle = TAU * t.lag_samples.fract() / n as f64;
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
            if gamma >= 0.9 {
                let h = xy / xx;
                if !h.re.is_finite() || !h.im.is_finite() {
                    return Err(invalid);
                }
                bin.h1 = Some((h.re, h.im));
            }
        }
        bins.push(bin);
    }
    Ok(PinkResponse {
        ticket: first.ticket,
        capture: ids,
        bins: bins.into_boxed_slice(),
    })
}
