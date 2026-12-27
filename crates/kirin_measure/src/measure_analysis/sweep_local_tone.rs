//! A sound that stays at one frequency (a hum line, a single frequency missing
//! from the output) is left over by the harmonic model. Where one such sound is
//! the main part of what is left, it joins the model and the window is solved
//! again. The limits a value must meet stay the same.
use super::matrix::{cholesky, forward, Matrix};
use super::*;
use rustfft::FftPlanner;

/// Most sounds added at one frequency.
pub(super) const MOST_TONES: usize = 3;
/// A sound is looked for only where one frequency carries this much of what is
/// left.
const LEAST_SHARE: f64 = 0.25;
/// A column of an added sound keeps at least this much of its squared length,
/// per sample, outside the harmonic model. This only guards the arithmetic: how
/// far such a column can be told from the model's is in the rows, which it
/// lengthens, and so in the bound. The shorter window at a low frequency holds
/// less than one cycle of a hum.
const LEAST_APART: f64 = 1e-3;
/// The frequency is stepped until it moves the phase by less than this across
/// half the window, or this many times.
const SETTLED: f64 = 1e-4;
const MOST_STEPS: usize = 10;

/// The added columns of one window, apart from the model's own.
pub(super) struct Tones {
    /// What the model's columns take of each added column.
    taken: Vec<Vec<f64>>,
    /// The part of each added column outside the model.
    apart: Vec<Vec<f64>>,
    /// Cholesky factor of their products, lower triangle by rows.
    factor: Vec<f64>,
}

impl Tones {
    /// None when a sound cannot be told from the model's columns.
    pub(super) fn new(matrix: &Matrix, residual: f64, fs: f64, tones: &[f64]) -> Option<Self> {
        let samples = matrix.span.samples.clone();
        let columns = tones.iter().flat_map(|&omega| {
            [f64::cos, f64::sin].map(|part| {
                let samples = samples.clone();
                samples.map(|i| part(omega * i as f64)).collect()
            })
        });
        let made = Self::from_columns(matrix, residual, fs, columns)?;
        let least = LEAST_APART * samples.len() as f64;
        (0..made.count())
            .all(|p| made.factor[p * (p + 1) / 2 + p].powi(2) >= least)
            .then_some(made)
    }

    fn from_columns(
        matrix: &Matrix,
        residual: f64,
        fs: f64,
        columns: impl Iterator<Item = Vec<f64>>,
    ) -> Option<Self> {
        let (mut taken, mut apart) = (Vec::new(), Vec::new());
        for column in columns {
            let x = matrix.solve(&column, residual, fs);
            apart.push(matrix.left(&column, &x, residual, fs));
            taken.push(x);
        }
        let size = apart.len();
        let mut factor = Vec::with_capacity(size * (size + 1) / 2);
        for p in 0..size {
            for q in 0..=p {
                factor.push(dot(&apart[p], &apart[q]));
            }
        }
        cholesky(&mut factor, size)?;
        Some(Self {
            taken,
            apart,
            factor,
        })
    }

    /// How much of each added column is in what is left.
    fn sizes(&self, left: &[f64]) -> Vec<f64> {
        let mut a: Vec<f64> = self.apart.iter().map(|w| dot(w, left)).collect();
        forward(&self.factor, &mut a);
        // The factor's transpose.
        for p in (0..a.len()).rev() {
            let done: f64 = (p + 1..a.len())
                .map(|q| self.factor[q * (q + 1) / 2 + p] * a[q])
                .sum();
            a[p] = (a[p] - done) / self.factor[p * (p + 1) / 2 + p];
        }
        a
    }

    /// Takes the added sounds out of a solution and what it leaves.
    pub(super) fn remove(&self, x: &mut [f64], left: &mut [f64]) {
        let a = self.sizes(left);
        for ((&a, taken), apart) in a.iter().zip(&self.taken).zip(&self.apart) {
            x.iter_mut().zip(taken).for_each(|(x, t)| *x -= a * t);
            left.iter_mut().zip(apart).for_each(|(l, w)| *l -= a * w);
        }
    }

    /// How much the added columns lengthen the inverse's row of one term, squared.
    pub(super) fn row(&self, term: usize) -> f64 {
        let mut v: Vec<f64> = self.taken.iter().map(|t| t[term]).collect();
        forward(&self.factor, &mut v);
        dot(&v, &v)
    }

    pub(super) fn count(&self) -> usize {
        self.apart.len()
    }
}

fn dot(a: &[f64], b: &[f64]) -> f64 {
    a.iter().zip(b).map(|(a, b)| a * b).sum()
}

/// Whether a sound stays more than one resolution of the window away from
/// where an order passes inside it. Nearer, it may be part of that harmonic.
pub(super) fn clear(matrix: &Matrix, fs: f64, omega: f64, order: usize) -> bool {
    let limit = fs * RESPONSE_SWEEP_RATE_FRACTION;
    let l = f64::from(RESPONSE_FRAMES - 1) / (limit / RESPONSE_SWEEP_START_HZ).ln();
    let passes = |i: usize| order as f64 * RESPONSE_SWEEP_START_HZ * (i as f64 / l).exp();
    let samples = &matrix.span.samples;
    let resolution = fs / samples.len() as f64;
    let hz = omega * fs / (2. * PI);
    hz < passes(samples.start) - resolution || hz > passes(samples.end - 1) + resolution
}

/// The frequency (radians per sample) of the one sound that carries much of
/// what is left over, or None.
pub(super) fn strongest(matrix: &Matrix, residual: f64, fs: f64, left: &[f64]) -> Option<f64> {
    let n = left.len();
    let energy = dot(left, left);
    let size = (8 * n).next_power_of_two();
    let mut spectrum = vec![Complex::new(0., 0.); size];
    for (slot, &v) in spectrum.iter_mut().zip(left) {
        slot.re = v;
    }
    FftPlanner::<f64>::new()
        .plan_fft_forward(size)
        .process(&mut spectrum);
    let (bin, peak) = (1..size / 2)
        .map(|k| (k, spectrum[k].norm_sqr()))
        .max_by(|a, b| a.1.total_cmp(&b.1))?;
    if !(energy > 0. && 2. * peak / n as f64 >= LEAST_SHARE * energy) {
        return None;
    }
    // Then the frequency whose columns explain it, outside the model's own:
    // a cosine, a sine and the same times the place give the step to it.
    let mut omega = bin as f64 * 2. * PI / size as f64;
    let samples = matrix.span.samples.clone();
    let half = 0.5 * n as f64;
    let middle = samples.start as f64 + half;
    for _ in 0..MOST_STEPS {
        let column = |sine: bool, slope: bool| -> Vec<f64> {
            samples
                .clone()
                .map(|i| {
                    let (s, c) = (omega * i as f64).sin_cos();
                    let place = if slope {
                        (i as f64 - middle) / half
                    } else {
                        1.
                    };
                    place * if sine { s } else { c }
                })
                .collect()
        };
        let columns = [(false, false), (true, false), (false, true), (true, true)];
        let columns = columns.into_iter().map(|(sine, slope)| column(sine, slope));
        let fit = Tones::from_columns(matrix, residual, fs, columns)?.sizes(left);
        let (a, b, c, d) = (fit[0], fit[1], fit[2], fit[3]);
        // A cos + B sin at a frequency d higher adds d B t cos - d A t sin.
        let step = (c * b - d * a) / (a * a + b * b) / half;
        // Not further than the width of the peak.
        omega += step.clamp(-PI / half, PI / half);
        if step.abs() * half < SETTLED {
            break;
        }
    }
    Some(omega)
}
