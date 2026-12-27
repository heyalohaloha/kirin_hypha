//! The gain of one steady tone played once: a lead, three windows of whole
//! periods, and a short tail. The last window is the value only when the three
//! and the short readings inside them say the level has stopped moving.

use super::settle::{settle_with_evidence, NoiseRange, Readings, Settling};
use std::f64::consts::TAU;
use std::ops::Range;

const WINDOW_SECONDS: f64 = 0.15;
const LOCAL_SECONDS: f64 = 0.025;
const TAIL_SECONDS: f64 = 0.1;
/// Kept clear before the first window.
const LEAD_SECONDS: f64 = 0.15;
/// How far the value may still be from where it ends.
const LINE_DB: f64 = 0.02;
/// How far apart the short readings may be besides their noise.
const LOCAL_LINE_DB: f64 = 0.05;
/// Harmonics fitted with the tone, so that distortion is not read as noise.
const HARMONICS: usize = 9;

#[derive(Debug, Clone, PartialEq)]
pub struct GainWindows {
    /// The three windows, in samples of the played tone.
    pub sections: [Range<usize>; 3],
    pub gains_db: [f64; 3],
    pub settling: Settling,
    pub(super) noise_range: NoiseRange,
}

/// Samples in the fewest whole periods lasting `seconds` or more.
fn whole_periods(seconds: f64, hz: f64, rate: f64) -> usize {
    ((seconds * hz).ceil().max(1.0) * rate / hz).round() as usize
}

/// The fewest samples of a tone that hold the lead, the three windows and the
/// tail. `None`: there is no tone to read at this rate and frequency.
pub fn fewest_frames(rate: f64, hz: f64) -> Option<usize> {
    if !(hz > 0.0 && rate > 0.0 && hz < rate * 0.49) {
        return None;
    }
    let lead = (LEAD_SECONDS * rate).ceil() as usize;
    let tail = (TAIL_SECONDS * rate).round() as usize;
    Some(lead + 3 * whole_periods(WINDOW_SECONDS, hz, rate) + tail)
}

/// Whether a take of `frames` samples holds what a gain is read from. The reader
/// and the reason shown for a take that is too short both ask this.
pub fn windows_fit(frames: usize, rate: f64, hz: f64) -> Option<bool> {
    fewest_frames(rate, hz).map(|fewest| frames >= fewest)
}

/// Amplitude of the tone in `x` by least squares, and the RMS of what the tone,
/// its harmonics and a constant leave unexplained.
fn fit(x: &[f64], cycles_per_sample: f64) -> Option<(f64, f64)> {
    let mut rest = x.to_vec();
    let mean = rest.iter().sum::<f64>() / rest.len() as f64;
    rest.iter_mut().for_each(|v| *v -= mean);
    let mut amplitude = None;
    let top = (0.49 / cycles_per_sample).floor() as usize;
    // Twice over: parts not quite orthogonal in a window settle on the second.
    let mut parts = vec![(0.0, 0.0); top.min(1 + HARMONICS)];
    for _ in 0..2 {
        for (h, part) in parts.iter_mut().enumerate() {
            let w = TAU * cycles_per_sample * (h + 1) as f64;
            let (mut cc, mut ss, mut cs, mut xc, mut xs) = (0.0, 0.0, 0.0, 0.0, 0.0);
            for (i, &v) in rest.iter().enumerate() {
                let (s, c) = (w * i as f64).sin_cos();
                cc += c * c;
                ss += s * s;
                cs += c * s;
                xc += v * c;
                xs += v * s;
            }
            let det = cc * ss - cs * cs;
            if det <= 0.0 {
                return None;
            }
            let (a, b) = ((xc * ss - xs * cs) / det, (xs * cc - xc * cs) / det);
            for (i, v) in rest.iter_mut().enumerate() {
                let (s, c) = (w * i as f64).sin_cos();
                *v -= a * c + b * s;
            }
            part.0 += a;
            part.1 += b;
        }
        amplitude = parts.first().map(|&(a, b): &(f64, f64)| a.hypot(b));
    }
    let rms = (rest.iter().map(|v| v * v).sum::<f64>() / rest.len() as f64).sqrt();
    Some((amplitude?, rms))
}

/// Gain in dB over `range`, and the standard deviation noise gives it. What a
/// second take of the same tone repeats is not noise, so the smaller of the two
/// noise readings is used.
fn gain(
    pre: &[f64],
    post: &[f64],
    other: Option<&[f64]>,
    range: Range<usize>,
    w: f64,
) -> Option<(f64, f64)> {
    let (sent, _) = fit(pre.get(range.clone())?, w)?;
    let (back, mut rms) = fit(post.get(range.clone())?, w)?;
    if let Some(other) = other {
        let pairs = post
            .get(range.clone())?
            .iter()
            .zip(other.get(range.clone())?);
        let apart: f64 = pairs.map(|(a, b)| (a - b) * (a - b)).sum();
        rms = rms.min((apart / (2.0 * range.len() as f64)).sqrt());
    }
    if !(sent > 0.0 && back > 0.0) {
        return None;
    }
    let sigma = 20.0 / std::f64::consts::LN_10 * (2.0 / range.len() as f64).sqrt() * rms / back;
    Some((20.0 * (back / sent).log10(), sigma))
}

/// `pre` and `post`: the whole tone, aligned sample for sample. `other`: the
/// same tone returned in another take, to tell noise from distortion.
pub fn read_gain_windows(
    pre: &[f64],
    post: &[f64],
    other: Option<&[f64]>,
    rate: f64,
    hz: f64,
) -> Option<GainWindows> {
    if pre.len() != post.len() || !windows_fit(pre.len(), rate, hz)? {
        return None;
    }
    let n = whole_periods(WINDOW_SECONDS, hz, rate);
    let tail = (TAIL_SECONDS * rate).round() as usize;
    let start = pre.len() - tail - 3 * n;
    let w = hz / rate;
    let sections: [Range<usize>; 3] = std::array::from_fn(|i| start + i * n..start + (i + 1) * n);
    let mut gains_db = [0.0; 3];
    let mut sigmas = [0.0; 3];
    for (i, section) in sections.iter().enumerate() {
        (gains_db[i], sigmas[i]) = gain(pre, post, other, section.clone(), w)?;
    }
    let step = whole_periods(LOCAL_SECONDS, hz, rate);
    let count = (3 * n / step).max(1);
    let mut local = Vec::with_capacity(count);
    let mut local_sigma = 0.0_f64;
    for i in 0..count {
        let at = start + i * step;
        let (value, sigma) = gain(pre, post, other, at..(at + step).min(start + 3 * n), w)?;
        local.push(value);
        local_sigma = local_sigma.max(sigma);
    }
    let (settling, noise_range) = settle_with_evidence(
        Readings {
            windows: gains_db,
            sigmas,
            hop: n as f64 / rate,
            local: &local,
            local_sigma,
        },
        LINE_DB,
        LOCAL_LINE_DB,
    )?;
    Some(GainWindows {
        sections,
        gains_db,
        settling,
        noise_range,
    })
}

#[cfg(test)]
#[path = "gain_windows_tests.rs"]
mod tests;
