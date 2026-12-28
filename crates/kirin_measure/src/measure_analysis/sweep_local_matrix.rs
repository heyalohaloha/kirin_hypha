//! The least-squares matrix of one window. Its columns are 1, cos n and sin n
//! of the sweep phase, and for the lowest orders the same times the place in
//! the window. Every product of two columns is a sum of one cosine or sine, so
//! the matrix is built from those sums. It depends on the rate, the frequency,
//! the width and the sample fraction of the delay alone: made once and kept.
use super::*;
use std::sync::OnceLock;

pub(super) struct Matrix {
    pub(super) span: Span,
    /// Highest order solved.
    pub(super) orders: usize,
    /// Orders that may move across the window.
    moving: usize,
    /// Cholesky factor, lower triangle by rows.
    factor: Vec<f64>,
    /// Length of the two rows of the inverse operator for orders 1 to 5.
    pub(super) rows: [f64; MAX_ORDER],
}

/// cos k and sin k of one sample for k = 0..=top.
fn waves(theta: f64, top: usize, cos: &mut [f64], sin: &mut [f64]) {
    let step = Complex::from_polar(1., theta);
    let mut z = Complex::new(1., 0.);
    for k in 0..=top {
        (cos[k], sin[k]) = (z.re, z.im);
        z *= step;
    }
}

/// One column: whether it carries the place in the window, sine, order.
type Column = (usize, bool, usize);

fn columns(orders: usize, moving: usize) -> Vec<Column> {
    let flat = |sine| (1..=orders).map(move |k| (0, sine, k));
    let slope = |sine| (1..=moving).map(move |k| (1, sine, k));
    std::iter::once((0, false, 0))
        .chain(flat(false))
        .chain(flat(true))
        .chain(slope(false))
        .chain(slope(true))
        .collect()
}

impl Matrix {
    fn make(span: Span, residual: f64, fs: f64) -> Option<Self> {
        let count = span.samples.len();
        let orders = MOST_ORDERS.min(count / SAMPLES_PER_ORDER);
        let moving = MOVING.min(orders);
        let top = 2 * orders;
        // Sums of u^p cos k and u^p sin k, p = 0, 1, 2.
        let mut sums = vec![[0.; 6]; top + 1];
        let (mut cos, mut sin) = (vec![0.; top + 1], vec![0.; top + 1]);
        for (i, &u) in span.samples.clone().zip(&span.at) {
            waves(phase(i, residual, fs), top, &mut cos, &mut sin);
            for (s, (&c, &v)) in sums.iter_mut().zip(cos.iter().zip(&sin)) {
                let (a, b) = (u * c, u * v);
                for (slot, x) in s.iter_mut().zip([c, a, u * a, v, b, u * b]) {
                    *slot += x;
                }
            }
        }
        let columns = columns(orders, moving);
        let size = columns.len();
        let product = |a: Column, b: Column| -> f64 {
            let power = a.0 + b.0;
            let (sum, apart) = (a.2 + b.2, a.2.abs_diff(b.2));
            let cosine = |k: usize| sums[k][power];
            // sin of a negative multiple changes sign.
            let sine = |k: usize, negative: bool| {
                if negative {
                    -sums[k][3 + power]
                } else {
                    sums[k][3 + power]
                }
            };
            0.5 * match (a.1, b.1) {
                (false, false) => cosine(apart) + cosine(sum),
                (true, true) => cosine(apart) - cosine(sum),
                // cos a sin b = (sin(a+b) - sin(a-b)) / 2
                (false, true) => sine(sum, false) - sine(apart, a.2 < b.2),
                (true, false) => sine(sum, false) - sine(apart, b.2 < a.2),
            }
        };
        let mut factor = vec![0.; size * (size + 1) / 2];
        for p in 0..size {
            for q in 0..=p {
                factor[p * (p + 1) / 2 + q] = product(columns[p], columns[q]);
            }
        }
        let gram = factor.clone();
        cholesky(&mut factor, size)?;
        if condition(&gram, &factor, size) > MOST_CONDITION {
            return None;
        }
        // The diagonal of the inverse is the squared length of L^-1 e.
        let diagonal = |k: usize| -> f64 {
            let mut x = vec![0.; size];
            x[k] = 1.;
            forward(&factor, &mut x);
            x.iter().map(|v| v * v).sum()
        };
        let rows = std::array::from_fn(|j| (diagonal(j + 1) + diagonal(orders + j + 1)).sqrt());
        Some(Self {
            span,
            orders,
            moving,
            factor,
            rows,
        })
    }

    /// The columns at one sample.
    fn row(&self, theta: f64, u: f64, cos: &mut [f64], sin: &mut [f64], row: &mut [f64]) {
        let (k, m) = (self.orders, self.moving);
        waves(theta, k, cos, sin);
        row[0] = 1.;
        row[1..=k].copy_from_slice(&cos[1..=k]);
        row[k + 1..=2 * k].copy_from_slice(&sin[1..=k]);
        for j in 1..=m {
            row[2 * k + j] = u * cos[j];
            row[2 * k + m + j] = u * sin[j];
        }
    }

    fn each(&self, residual: f64, fs: f64, mut with: impl FnMut(usize, &[f64])) {
        let k = self.orders;
        let (mut cos, mut sin) = (vec![0.; k + 1], vec![0.; k + 1]);
        let mut row = vec![0.; 2 * (k + self.moving) + 1];
        for (at, (i, &u)) in self.span.samples.clone().zip(&self.span.at).enumerate() {
            self.row(phase(i, residual, fs), u, &mut cos, &mut sin, &mut row);
            with(at, &row);
        }
    }

    pub(super) fn solve(&self, post: &[f64], residual: f64, fs: f64) -> Vec<f64> {
        let mut x = vec![0.; 2 * (self.orders + self.moving) + 1];
        self.each(residual, fs, |at, row| {
            let y = post[at];
            for (slot, v) in x.iter_mut().zip(row) {
                *slot += v * y;
            }
        });
        forward(&self.factor, &mut x);
        backward(&self.factor, &mut x);
        x
    }

    /// What the model does not explain of each sample.
    pub(super) fn left(&self, post: &[f64], x: &[f64], residual: f64, fs: f64) -> Vec<f64> {
        let mut left = vec![0.; post.len()];
        self.each(residual, fs, |at, row| {
            let model: f64 = row.iter().zip(x).map(|(a, b)| a * b).sum();
            left[at] = post[at] - model;
        });
        left
    }
}

/// In place; None when the matrix is not positive.
pub(super) fn cholesky(a: &mut [f64], n: usize) -> Option<()> {
    for p in 0..n {
        let start = p * (p + 1) / 2;
        for q in 0..=p {
            let other = q * (q + 1) / 2;
            let done: f64 = (0..q).map(|k| a[start + k] * a[other + k]).sum();
            let v = a[start + q] - done;
            if q == p {
                if !(v > 0. && v.is_finite()) {
                    return None;
                }
                a[start + q] = v.sqrt();
            } else {
                a[start + q] = v / a[other + q];
            }
        }
    }
    Some(())
}

pub(super) fn forward(factor: &[f64], x: &mut [f64]) {
    for p in 0..x.len() {
        let row = &factor[p * (p + 1) / 2..];
        let done: f64 = row[..p].iter().zip(&x[..p]).map(|(a, b)| a * b).sum();
        x[p] = (x[p] - done) / row[p];
    }
}

fn backward(factor: &[f64], x: &mut [f64]) {
    for p in (0..x.len()).rev() {
        let row = &factor[p * (p + 1) / 2..];
        x[p] /= row[p];
        let v = x[p];
        for (slot, a) in x[..p].iter_mut().zip(row) {
            *slot -= a * v;
        }
    }
}

/// Condition of the column matrix: the root of the ratio of the largest to the
/// smallest eigenvalue of its products, each by repeated application.
fn condition(gram: &[f64], factor: &[f64], n: usize) -> f64 {
    let length = |v: &[f64]| v.iter().map(|x| x * x).sum::<f64>().sqrt();
    let start: Vec<f64> = (0..n).map(|i| 1. + (i as f64 * 0.7).sin()).collect();
    let (mut most, mut inverse_least) = (0., 0.);
    let mut v = start.clone();
    let mut w = start;
    for _ in 0..40 {
        let size = length(&v);
        v.iter_mut().for_each(|x| *x /= size);
        let mut next = vec![0.; n];
        for p in 0..n {
            let row = &gram[p * (p + 1) / 2..];
            for q in 0..p {
                next[p] += row[q] * v[q];
                next[q] += row[q] * v[p];
            }
            next[p] += row[p] * v[p];
        }
        most = length(&next);
        v = next;
        let size = length(&w);
        w.iter_mut().for_each(|x| *x /= size);
        forward(factor, &mut w);
        backward(factor, &mut w);
        inverse_least = length(&w);
    }
    (most * inverse_least).sqrt()
}

/// The matrices of one rate and sample fraction, each made when first asked.
pub(super) struct Matrices {
    residual: f64,
    slots: Vec<OnceLock<Option<Matrix>>>,
}

/// Window kinds: wide and narrow for each width.
const KINDS: usize = 2 * WIDTHS.len();

impl Matrices {
    pub(super) fn get(&self, fs: f64, i: usize, kind: usize) -> Option<&Matrix> {
        self.slots[i * KINDS + kind]
            .get_or_init(|| {
                let width = WIDTHS[kind / 2] / if kind.is_multiple_of(2) { 1. } else { 2. };
                Matrix::make(span(fs, FREQ[i], width)?, self.residual, fs)
            })
            .as_ref()
    }
}

/// Sets kept: each holds some tens of megabytes.
const MOST_KEPT: usize = 4;

pub(super) fn kept(fs: f64, residual: f64) -> Arc<Matrices> {
    type Kept = (u64, u64, Arc<Matrices>);
    static KEPT: Mutex<Vec<Kept>> = Mutex::new(Vec::new());
    let key = (fs.to_bits(), residual.to_bits());
    let mut kept = KEPT.lock().unwrap_or_else(|e| e.into_inner());
    if let Some(found) = kept.iter().find(|k| (k.0, k.1) == key) {
        return found.2.clone();
    }
    let made = Arc::new(Matrices {
        residual,
        slots: (0..FREQ.len() * KINDS).map(|_| OnceLock::new()).collect(),
    });
    if kept.len() >= MOST_KEPT {
        kept.remove(0);
    }
    kept.push((key.0, key.1, made.clone()));
    made
}
