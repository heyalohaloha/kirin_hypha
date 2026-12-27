//! Harmonics of the sweep read where they are made: around the moment the sweep
//! passes a frequency, DC and every order the samples can carry are solved
//! together by least squares against the sweep's own phase. A folded order is
//! the same cosine on the same samples, so it needs no special case. A value is
//! kept only when a shorter window agrees and what the model leaves unexplained
//! cannot move it by more than 0.1 dB.
use super::*;
use crate::measure_probe_delay::split_lag;
use std::sync::{Arc, Mutex};

#[path = "sweep_local_matrix.rs"]
mod matrix;
use matrix::{Matrices, Matrix};
#[path = "sweep_local_tone.rs"]
mod tone;
use tone::Tones;

/// Highest order solved, and no more than one per this many samples.
const MOST_ORDERS: usize = 96;
const SAMPLES_PER_ORDER: usize = 8;
/// Orders whose size may also move across the window: a filter behind a
/// distortion changes its harmonics within a fraction of an octave.
const MOVING: usize = 8;
/// Half widths in octaves, tried in this order; the shorter window has half.
const WIDTHS: [f64; 3] = [0.12, 0.24, 0.5];
const LEAST_SAMPLES: usize = 200;
const LEAST_CYCLES: f64 = 2.;
const MOST_CONDITION: f64 = 1e4;
/// 0.1 dB between the two windows and between the takes, 2 % of possible error.
pub(super) const AGREEMENT_DB: f64 = 0.1;
const MOST_ERROR: f64 = 0.02;
/// An amplitude at or under this is nothing.
const NOTHING: f64 = 1. / (1u64 << 25) as f64;
/// The sweep's end fade, in seconds: the excitation is not whole there.
const FADE_SECONDS: f64 = 0.010;

/// The aligned body of one take: `post[i]` is the path's answer to the sweep at
/// sample `i - residual`.
#[derive(Clone)]
pub(crate) struct Body {
    post: Arc<[f32]>,
    residual: f64,
}

impl Body {
    pub(crate) fn new(post: &[f32], delay_samples: f64) -> Self {
        Self {
            post: post.into(),
            residual: split_lag(delay_samples).1,
        }
    }
}

/// One order of one take at one frequency.
#[derive(Clone, Copy)]
pub(super) struct Reading {
    /// Complex amplitude in the post signal, wide window.
    pub(super) z: Complex<f64>,
    /// Amplitude of this order over the first.
    pub(super) ratio: f64,
    /// The shorter window reads the same ratio.
    steady: bool,
    /// What is left unexplained cannot move either by more than allowed.
    bounded: bool,
}

impl Reading {
    pub(super) fn nothing(&self) -> bool {
        self.z.norm() <= NOTHING
    }
    pub(super) fn holds(&self) -> bool {
        self.steady && self.bounded
    }
}

/// Per report frequency, orders 2 to 5; None where the windows cannot read.
pub(super) type Readings = Vec<[Option<Reading>; MAX_ORDER - 1]>;

fn phase(i: usize, residual: f64, fs: f64) -> f64 {
    let limit = fs * RESPONSE_SWEEP_RATE_FRACTION;
    let k = (limit / RESPONSE_SWEEP_START_HZ).ln() * fs / f64::from(RESPONSE_FRAMES - 1);
    2. * PI * RESPONSE_SWEEP_START_HZ * (k * (i as f64 - residual) / fs).exp_m1() / k
}

/// Where the sweep is within `width` octaves of one frequency.
#[derive(Clone)]
struct Span {
    samples: std::ops::Range<usize>,
    /// Octaves from that frequency at each sample, over `width`.
    at: Vec<f64>,
}

/// None without enough samples and cycles.
fn span(fs: f64, hz: f64, width: f64) -> Option<Span> {
    let n = RESPONSE_FRAMES as usize;
    let limit = fs * RESPONSE_SWEEP_RATE_FRACTION;
    let l = (n - 1) as f64 / (limit / RESPONSE_SWEEP_START_HZ).ln();
    let at = |f: f64| l * (f / RESPONSE_SWEEP_START_HZ).ln();
    let whole = (FADE_SECONDS * fs).ceil() as usize;
    let low = (at(hz * (-width).exp2()).ceil().max(0.) as usize).max(whole);
    let high = (at(hz * width.exp2()).floor().max(0.) as usize).min(n - 1 - whole);
    if high + 1 < low + LEAST_SAMPLES {
        return None;
    }
    let cycles = (phase(high, 0., fs) - phase(low, 0., fs)) / (2. * PI);
    let centre = at(hz);
    (cycles >= LEAST_CYCLES).then(|| Span {
        samples: low..high + 1,
        at: (low..=high)
            .map(|i| (i as f64 - centre) / (l * std::f64::consts::LN_2 * width))
            .collect(),
    })
}

/// The two windows one frequency is read with, by their matrices: the first
/// width that all three takes can read.
fn windows<'a>(made: &'a [Arc<Matrices>; 3], fs: f64, i: usize) -> Option<[[&'a Matrix; 3]; 2]> {
    let limit = fs * RESPONSE_SWEEP_RATE_FRACTION;
    let hz = FREQ[i];
    WIDTHS.iter().enumerate().find_map(|(w, &width)| {
        if hz * width.exp2() > limit {
            return None;
        }
        let both = |half: usize| -> Option<[&'a Matrix; 3]> {
            let [a, b, c] = made.each_ref().map(|m| m.get(fs, i, 2 * w + half));
            Some([a?, b?, c?])
        };
        Some([both(0)?, both(1)?])
    })
}

/// The solution of one window for the three takes, and how far what it leaves
/// unexplained can move a term, per unit of that term's row of the inverse.
struct Window {
    coefficients: [Vec<f64>; 3],
    /// Highest order solved, and the rows of orders 1 to 5 of each take.
    orders: usize,
    rows: [[f64; MAX_ORDER]; 3],
    unexplained: f64,
    /// What the three leave on average.
    left: Vec<f64>,
}

/// None when an added sound cannot be told from the model's columns.
fn solve(takes: [&Body; 3], matrices: [&Matrix; 3], fs: f64, tones: &[f64]) -> Option<Window> {
    let mut coefficients: [Vec<f64>; 3] = Default::default();
    let mut left: [Vec<f64>; 3] = Default::default();
    let orders = matrices[0].orders;
    let mut rows: [[f64; MAX_ORDER]; 3] = matrices.map(|m| m.rows);
    // One delay for the three takes, as a rule: the added columns are then one.
    let mut made: Option<(u64, Tones)> = None;
    let mut added = 0;
    for t in 0..3 {
        let (matrix, residual) = (matrices[t], takes[t].residual);
        let post: Vec<f64> = takes[t].post[matrix.span.samples.clone()]
            .iter()
            .map(|&v| f64::from(v))
            .collect();
        coefficients[t] = matrix.solve(&post, residual, fs);
        left[t] = matrix.left(&post, &coefficients[t], residual, fs);
        if !tones.is_empty() {
            if made.as_ref().is_none_or(|m| m.0 != residual.to_bits()) {
                made = Some((residual.to_bits(), Tones::new(matrix, residual, fs, tones)?));
            }
            let sounds = &made.as_ref()?.1;
            sounds.remove(&mut coefficients[t], &mut left[t]);
            for (k, row) in rows[t].iter_mut().enumerate() {
                let more = sounds.row(k + 1) + sounds.row(orders + k + 1);
                *row = (*row * *row + more).sqrt();
            }
            added = sounds.count();
        }
    }
    let pairs = [(0, 1), (0, 2), (1, 2)];
    // What the three leave alike: noise of its own averages out of the product
    // of two takes.
    let shared: f64 = pairs
        .iter()
        .map(|&(a, b)| -> f64 { left[a].iter().zip(&left[b]).map(|(x, y)| x * y).sum() })
        .sum::<f64>()
        / 3.;
    // Random noise, from how the takes differ.
    let apart: f64 = pairs
        .iter()
        .map(|&(a, b)| -> f64 {
            left[a]
                .iter()
                .zip(&left[b])
                .map(|(x, y)| (x - y).powi(2))
                .sum()
        })
        .sum();
    let samples = left[0].len();
    let free = samples.saturating_sub(coefficients[0].len() + added).max(1);
    let variance = apart / (6 * free) as f64;
    let common = (shared + 3. * variance * (samples as f64 / 3.).sqrt())
        .max(0.)
        .sqrt();
    let mean = (0..samples)
        .map(|i| (left[0][i] + left[1][i] + left[2][i]) / 3.)
        .collect();
    Some(Window {
        coefficients,
        orders,
        rows,
        unexplained: common + 3. * variance.sqrt(),
        left: mean,
    })
}

/// Orders 2 to 5 of the three takes.
type Orders = [[Option<Reading>; MAX_ORDER - 1]; 3];

/// From the wide and narrow solutions of one frequency.
fn readings(solved: &[Window; 2], fs: f64, hz: f64) -> Orders {
    let mut out = [[None; MAX_ORDER - 1]; 3];
    for m in 2..=MAX_ORDER {
        if m as f64 * hz >= 0.5 * fs {
            continue;
        }
        for (t, row) in out.iter_mut().enumerate() {
            let size = |w: usize, k: usize| {
                let c = &solved[w].coefficients[t];
                c[k].hypot(c[solved[w].orders + k])
            };
            let ratio = size(0, m) / size(0, 1);
            let short = size(1, m) / size(1, 1);
            let error = [1, m]
                .iter()
                .map(|&k| solved[0].unexplained * solved[0].rows[t][k - 1] / size(0, k))
                .fold(0.0_f64, f64::max);
            let c = &solved[0].coefficients[t];
            row[m - 2] = Some(Reading {
                z: Complex::new(c[m], -c[solved[0].orders + m]),
                ratio,
                steady: (20. * (ratio / short).log10()).abs() <= AGREEMENT_DB,
                bounded: error <= MOST_ERROR,
            });
        }
    }
    out
}

/// One frequency of the three takes. Readings that do not hold are solved again
/// with the sounds that stay at one frequency added, one at a time.
fn read_at(
    takes: [&Body; 3],
    [wide, narrow]: [[&Matrix; 3]; 2],
    fs: f64,
    hz: f64,
) -> Option<Orders> {
    let mut solved = [solve(takes, wide, fs, &[])?, solve(takes, narrow, fs, &[])?];
    let mut out = readings(&solved, fs, hz);
    let mut tones = Vec::new();
    while tones.len() < tone::MOST_TONES && out.iter().flatten().flatten().any(|r| !r.holds()) {
        let found = tone::strongest(wide[0], takes[0].residual, fs, &solved[0].left);
        let Some(omega) = found else {
            break;
        };
        // A sound at the fundamental changes no reading.
        if !tone::clear(wide[0], fs, omega, 1) {
            break;
        }
        tones.push(omega);
        let (Some(a), Some(b)) = (
            solve(takes, wide, fs, &tones),
            solve(takes, narrow, fs, &tones),
        ) else {
            break;
        };
        solved = [a, b];
        let again = readings(&solved, fs, hz);
        let apart = |order| tones.iter().all(|&w| tone::clear(wide[0], fs, w, order));
        for (old, new) in out.iter_mut().zip(&again) {
            for (j, (old, new)) in old.iter_mut().zip(new).enumerate() {
                // Never a sound near the fundamental or the order read.
                if old.is_some_and(|r| !r.holds()) && new.is_some_and(|r| r.holds()) && apart(j + 2)
                {
                    *old = *new;
                }
            }
        }
    }
    Some(out)
}

/// Read the three takes of one measurement.
pub(super) fn read(takes: [&Body; 3], fs: f64) -> [Readings; 3] {
    let mut out: [Readings; 3] = std::array::from_fn(|_| vec![[None; MAX_ORDER - 1]; FREQ.len()]);
    if takes
        .iter()
        .any(|t| t.post.len() != RESPONSE_FRAMES as usize)
    {
        return out;
    }
    let made = takes.map(|t| matrix::kept(fs, t.residual));
    for (i, hz) in FREQ.into_iter().enumerate() {
        let Some([wide, narrow]) = windows(&made, fs, i) else {
            continue;
        };
        let Some(found) = read_at(takes, [wide, narrow], fs, hz) else {
            continue;
        };
        for (out, row) in out.iter_mut().zip(found) {
            out[i] = row;
        }
    }
    out
}

#[cfg(test)]
#[path = "sweep_local_truth_tests.rs"]
mod truth_tests;
