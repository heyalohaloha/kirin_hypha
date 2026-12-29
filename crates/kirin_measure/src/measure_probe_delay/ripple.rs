//! Two arrivals of one sound leave an even ripple along frequency, in the size
//! of the return. An equaliser alone changes that size slowly, however much it
//! turns the phase, so the ripple tells the two apart where the correlation does
//! not. Non-realtime; it only adds a second arrival, never takes one away.
use rustfft::{num_complex::Complex, FftPlanner};
use std::f64::consts::TAU;

/// A return counts from this part of the first: just under the 0.7 of the
/// correlation, which the ripple reads up to 7 % lower.
const RETURN: f64 = 0.65;
const NEAREST_SECONDS: f64 = 90.0e-6;
const FARTHEST_SECONDS: f64 = 5.0e-3;
/// Fewer turns than this inside the band look like one narrow peak or notch.
const TURNS: f64 = 3.4;
const LOWEST_HZ: f64 = 200.0;
const HIGHEST_OF_RATE: f64 = 0.4;
/// Above a cut-off (26 dB down, in natural log) there is nothing to read.
const CUT_OFF: f64 = 3.0;
/// What the window cuts off the end of the mark is left out where it takes this
/// much of the size on average, and no bin inside may miss more than `HOLE`.
const CUT_BY_WINDOW: f64 = 0.25;
const HOLE: f64 = 1.5;
/// How much of the first arrival the second has to reach by itself.
const LEAST_AGAIN: f64 = 0.5;
const FEWEST_BINS: usize = 64;
/// How much later than the first arrival an equaliser can put the peak. The
/// window starts this far ahead, so the loud body after the mark stays out of it.
const AHEAD_SECONDS: f64 = 0.002;

/// The ripple at one spacing after another, from the size of the return.
struct Band {
    /// Tapered natural log of the size, its slow part taken out; the sum of the
    /// taper is 1.
    size: Vec<f64>,
    hz: f64,
}

fn spectrum(v: &[f32]) -> Vec<Complex<f64>> {
    let size = 2 * v.len();
    let mut z = vec![Complex::new(0., 0.); size];
    for (to, &x) in z.iter_mut().zip(v) {
        to.re = f64::from(x);
    }
    FftPlanner::<f64>::new()
        .plan_fft_forward(size)
        .process(&mut z);
    z.truncate(size / 2);
    z
}

/// Natural log of the return over the reference, per bin.
fn sizes(sent: &[Complex<f64>], observed: &[f32]) -> Vec<f64> {
    let top = sent.iter().map(|x| x.norm_sqr()).fold(0., f64::max);
    sent.iter()
        .zip(spectrum(observed))
        .map(|(r, c)| {
            let ratio = r.norm() * c.norm() / (r.norm_sqr() + 1.0e-9 * top);
            ratio.max(1.0e-30).ln()
        })
        .collect()
}

/// The bins from 200 Hz up to 0.4 of the rate, to where the window still holds
/// the mark (`whole`: the mark alone in it), or to a cut-off below that.
fn range(sizes: &[f64], whole: &[f64], hz: f64, rate: f64) -> Option<(usize, usize)> {
    let bin = |f: f64| (f / hz).ceil() as usize;
    let low = bin(LOWEST_HZ);
    let last = bin(HIGHEST_OF_RATE * rate).min(sizes.len());
    let down = |sizes: &[f64], mut high: usize, least: f64| {
        while high > low + FEWEST_BINS && sizes[high - 16..high].iter().sum::<f64>() / 16. < least {
            high -= 16;
        }
        high
    };
    let high = down(whole, last, -CUT_BY_WINDOW);
    if whole.get(low..high)?.iter().any(|&size| size < -HOLE) {
        return None;
    }
    let mut middle = sizes.get(low..bin(8_000.).min(high))?.to_vec();
    middle.sort_by(f64::total_cmp);
    let high = down(sizes, high, middle.get(middle.len() / 2)? - CUT_OFF);
    (high > low + FEWEST_BINS).then_some((low, high))
}

impl Band {
    fn new(sizes: &[f64], (low, high): (usize, usize), hz: f64) -> Self {
        let count = (high - low) as f64;
        let at = |i: usize| (i as f64 + 0.5) / count;
        let taper: Vec<f64> = (0..high - low)
            .map(|i| 0.5 - 0.5 * (TAU * at(i)).cos())
            .collect();
        let total: f64 = taper.iter().sum();
        let mean = |f: &dyn Fn(usize) -> f64| {
            taper.iter().enumerate().map(|(i, w)| w * f(i)).sum::<f64>() / total
        };
        // A level, a slope and a bend: the slow part of any equaliser.
        let slope = |i: usize| 2. * at(i) - 1.;
        let square = mean(&|i| slope(i).powi(2));
        let bend = |i: usize| slope(i).powi(2) - square;
        let own = |i: usize| sizes[low + i];
        let level = mean(&own);
        let along = mean(&|i| slope(i) * own(i)) / square;
        let across = mean(&|i| bend(i) * own(i)) / mean(&|i| bend(i).powi(2));
        let size = (0..high - low)
            .map(|i| taper[i] / total * (own(i) - level - along * slope(i) - across * bend(i)))
            .collect();
        Self { size, hz }
    }

    fn width(&self) -> f64 {
        (self.size.len() - 1) as f64 * self.hz
    }

    fn ripple(&self, seconds: f64) -> f64 {
        let step = Complex::from_polar(1., -TAU * seconds * self.hz);
        let mut turn = Complex::new(1., 0.);
        let mut sum = Complex::new(0., 0.);
        for size in &self.size {
            sum += turn * size;
            turn *= step;
        }
        sum.norm()
    }
}

/// How strongly the start of the mark stands at `at` in `captured`, a few samples
/// to either side included. Only what comes before the loud body is compared.
fn strength(reference: &[f32], captured: &[f32], at: usize, rate: f64) -> f64 {
    let reach = (3.0e-5 * rate) as usize;
    (at.saturating_sub(reach)..=at + reach)
        .filter_map(|from| captured.get(from..from + reference.len()))
        .map(|back| {
            let both = reference.iter().zip(back);
            both.map(|(&r, &x)| f64::from(r) * f64::from(x))
                .sum::<f64>()
                .abs()
        })
        .fold(0., f64::max)
}

/// Where the mark comes in twice around `lag` in `captured`, the weaker one at
/// `RETURN` of the other or more. `reference` is the whole mark.
pub(super) fn second_path(
    reference: &[f32],
    captured: &[f32],
    rate: u32,
    lag: usize,
) -> Option<[usize; 2]> {
    let (n, per_second) = (reference.len(), f64::from(rate));
    let ahead = (AHEAD_SECONDS * per_second).round() as usize;
    if n < 2_048 || ahead >= n {
        return None;
    }
    let hz = per_second / (2 * n) as f64;
    let window: Vec<f32> = (0..n)
        .map(|i| {
            (lag + i)
                .checked_sub(ahead)
                .map_or(Some(0.), |at| captured.get(at).copied())
        })
        .collect::<Option<_>>()?;
    let own = spectrum(reference);
    // The mark with a second one `behind` it, cut off by the same window.
    let with_return = |behind: usize, part: f64| {
        let mut back = vec![0_f32; n];
        for (i, &x) in reference.iter().enumerate() {
            for (at, size) in [(i + ahead, 1.), (i + ahead + behind, part)] {
                if let Some(to) = back.get_mut(at) {
                    *to += (size * f64::from(x)) as f32;
                }
            }
        }
        sizes(&own, &back)
    };
    let whole = with_return(0, 0.);
    let less =
        |sizes: Vec<f64>| -> Vec<f64> { sizes.iter().zip(&whole).map(|(a, b)| a - b).collect() };
    let found = less(sizes(&own, &window));
    let span = range(&found, &whole, hz, per_second)?;
    let band = Band::new(&found, span, hz);
    let nearest = (TURNS / band.width()).max(NEAREST_SECONDS);
    let step = 0.25 / band.width();
    // What a return of `RETURN` leaves at one spacing.
    let expected = |behind: usize| {
        Band::new(&less(with_return(behind, RETURN)), span, hz).ripple(behind as f64 / per_second)
    };
    // Where the start of the mark stands again, `behind` before or after `lag`. The
    // size alone does not say which. It has to stand there by itself: a distorted
    // sweep ripples too, by harmonics that never reach half of it.
    let again = |behind: usize| {
        let start = &reference[..n.saturating_sub(2 * behind)];
        let stands = |at: usize| strength(start, captured, at, per_second);
        let before = lag.checked_sub(behind).map_or(0., stands);
        let after = stands(lag + behind);
        (before.max(after) >= LEAST_AGAIN * stands(lag)).then_some(match before > after {
            true => [lag.saturating_sub(behind), lag],
            false => [lag, lag + behind],
        })
    };
    let mut best: Option<(f64, [usize; 2])> = None;
    // The slow part of an equaliser rises towards the near end: each part of the
    // span names its own strongest spacing.
    for (from, to) in [(0., 4.0e-4), (4.0e-4, 1.6e-3), (1.6e-3, FARTHEST_SECONDS)] {
        let mut top = (0_f64, 0_f64);
        let mut at = nearest;
        while at < to {
            if at >= from {
                let size = band.ripple(at);
                if size > top.0 {
                    top = (size, at);
                }
            }
            at += step;
        }
        let behind = (top.1 * per_second).round() as usize;
        if behind == 0 {
            continue;
        }
        let part = top.0 / expected(behind).max(f64::MIN_POSITIVE);
        if part >= 1. && best.is_none_or(|(held, _)| part > held) {
            best = again(behind).map(|two| (part, two)).or(best);
        }
    }
    best.map(|(_, two)| two)
}
