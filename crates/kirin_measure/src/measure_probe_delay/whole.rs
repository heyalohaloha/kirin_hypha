//! The stand-alone mark read over its whole length.
use super::{estimate, DelayError, PilotDelay, SIDE_LOBE_SECONDS};

const PARTS: usize = 16;
/// How much of what stands in each part has to be the mark's own frequency
/// there. Two arrivals of like strength leave 0.71, a missing part nothing.
const LEAST_OWN: f64 = 0.78;

/// The delay from all the frequencies of the stand-alone mark at once. The middle
/// of that mark holds only part of the band above 48 kHz, where a boost can leave
/// it several nearly equal peaks; the whole mark has one. Admitted only when every
/// part of the mark came back at that place, and nothing else beside it.
pub fn estimate_whole_mark_delay_with_bin(
    mark: &[f32],
    captured: &[f32],
    rate: u32,
    max_lag: usize,
) -> Result<(PilotDelay, usize), DelayError> {
    let mut two = None;
    let (read, bin) = estimate(mark, captured, rate, max_lag, &mut two)?;
    let near = f64::from(rate) * SIDE_LOBE_SECONDS;
    if two.is_some_and(|[a, b]: [usize; 2]| a.abs_diff(b) as f64 > near) {
        return Err(DelayError::Ambiguous);
    }
    let back = captured
        .get(bin..bin + mark.len())
        .ok_or(DelayError::NoProof)?;
    let whole = (0..PARTS).all(|part| {
        let at = part * mark.len() / PARTS..(part + 1) * mark.len() / PARTS;
        own_share(mark, back, at) >= LEAST_OWN
    });
    whole.then_some((read, bin)).ok_or(DelayError::NoProof)
}

/// How much of `back` in one part is the mark there, at any phase: the size of its
/// projection on the mark and on the mark a quarter turn on (its slope).
fn own_share(mark: &[f32], back: &[f32], at: std::ops::Range<usize>) -> f64 {
    let sample = |i: usize| mark.get(i).copied().map_or(0., f64::from);
    let [mut rr, mut qq, mut rq, mut xx, mut xr, mut xq] = [0_f64; 6];
    for i in at {
        let (r, x) = (sample(i), f64::from(back[i]));
        let q = sample(i + 1) - i.checked_sub(1).map_or(0., sample);
        rr += r * r;
        qq += q * q;
        rq += r * q;
        xx += x * x;
        xr += x * r;
        xq += x * q;
    }
    let own = (xr * xr * qq - 2. * xr * xq * rq + xq * xq * rr) / (rr * qq - rq * rq);
    let share = own / xx;
    if share.is_finite() {
        share.max(0.).sqrt()
    } else {
        0.
    }
}
