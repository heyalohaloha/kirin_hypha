//! The 1 kHz amplitude of each one-millisecond window, at every rate, and when
//! the gain it makes first and last passes a level.

/// One millisecond in samples. Not a whole number of carrier cycles at every
/// rate, so the amplitude is fitted rather than averaged.
pub(super) fn aperture(rate: u32) -> Option<usize> {
    (rate >= 8_000).then(|| ((rate + 500) / 1000) as usize)
}

/// Least-squares amplitude of a 1 kHz sinusoid in every window of `pcm`,
/// one value per starting sample.
pub(super) fn amplitude(pcm: &[f32], rate: u32) -> Option<Vec<f64>> {
    let width = aperture(rate)?;
    if pcm.len() < width {
        return None;
    }
    let step = std::f64::consts::TAU * 1000. / f64::from(rate);
    let term = |i: usize| {
        let (s, c) = (step * i as f64).sin_cos();
        let x = f64::from(pcm[i]);
        [c * c, s * s, c * s, x * c, x * s]
    };
    let mut sum = [0.; 5];
    let mut out = Vec::with_capacity(pcm.len() + 1 - width);
    for start in 0..=pcm.len() - width {
        if start % 4096 == 0 {
            // Start the running sums afresh so their rounding cannot pile up.
            sum = [0.; 5];
            for i in start..start + width {
                sum.iter_mut().zip(term(i)).for_each(|(a, b)| *a += b);
            }
        } else {
            let (old, new) = (term(start - 1), term(start + width - 1));
            for ((a, old), new) in sum.iter_mut().zip(old).zip(new) {
                *a += new - old;
            }
        }
        let [cc, ss, cs, xc, xs] = sum;
        let det = cc * ss - cs * cs;
        let a = (xc * ss - xs * cs) / det;
        let b = (xs * cc - xc * cs) / det;
        let level = a.hypot(b);
        if !level.is_finite() || level <= 0. {
            return None;
        }
        out.push(level);
    }
    Some(out)
}

/// A time read from the gain trace, in ms from the level step. `first` and
/// `last` are equal unless the gain came back across the level.
#[derive(Clone, Copy, Debug, PartialEq)]
pub(super) struct Time {
    pub first_ms: f64,
    pub last_ms: f64,
    /// Too fast for the window: only "no longer than `last_ms`" is known.
    pub below: bool,
}

/// Time to 63 % of the change, and from 10 % to 90 %. `gain` holds one value per
/// window start, beginning one window before the level step, so that a change
/// faster than the window is still seen; a value belongs to the centre of its
/// window. None when the gain does not stay across a level before the trace ends.
pub(super) fn times(
    gain: &[f32],
    initial: f64,
    settled: f64,
    rate: u32,
    lag_fraction: f64,
) -> Option<[Time; 2]> {
    let width = aperture(rate)?;
    let ms = 1000. / f64::from(rate);
    let window_ms = width as f64 * ms;
    let centre_ms = ((width - 1) as f64 * 0.5 - width as f64 - lag_fraction) * ms;
    let change = settled - initial;
    let progress = |i: usize| (f64::from(gain[i]) - initial) / change;
    // When the trace passes `level` between samples i-1 and i.
    let at = |i: usize, level: f64| {
        let part = if i == 0 {
            0.
        } else {
            let (a, b) = (progress(i - 1), progress(i));
            i as f64 - 1. + ((level - a) / (b - a)).clamp(0., 1.)
        };
        part * ms + centre_ms
    };
    let crossing = |level: f64| -> Option<(f64, f64)> {
        let first = (0..gain.len()).find(|&i| progress(i) >= level)?;
        let last = (0..gain.len())
            .rev()
            .find(|&i| progress(i) < level)
            .map_or(0, |i| i + 1);
        (last < gain.len()).then(|| (at(first, level), at(last, level)))
    };
    let (t10, t63, t90) = (crossing(0.1)?, crossing(0.63)?, crossing(0.9)?);
    // The window only lengthens a change, so a reading close to its length says
    // no more than "no longer than this".
    let time = |first: f64, last: f64| {
        let below = first < 1.2 * window_ms;
        let last = last.max(window_ms);
        Time {
            first_ms: if below { last } else { first },
            last_ms: last,
            below,
        }
    };
    Some([time(t63.0, t63.1), time(t90.0 - t10.0, t90.1 - t10.0)])
}

#[cfg(test)]
#[path = "measure_dynamic_envelope_tests.rs"]
mod tests;
