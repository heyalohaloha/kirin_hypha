//! Joint finite-window sinusoidal LS with every supported harmonic retained.
//! Large-order normal equations are Hermitian Toeplitz in the equivalent
//! complex basis, so CG products use FFT convolution rather than dense Gram.
use rustfft::{num_complex::Complex64 as C, Fft, FftPlanner};
use std::sync::Arc;
type Fft64 = Arc<dyn Fft<f64>>;
fn phase(a: f64) -> C {
    C::from_polar(1.0, a)
}
fn finite(z: C) -> bool {
    z.re.is_finite() && z.im.is_finite()
}
struct Operator {
    n: usize,
    order: usize,
    m: usize,
    len: usize,
    kernel: Vec<C>,
    fwd: Fft64,
    inv: Fft64,
}
impl Operator {
    fn new(n: usize, order: usize, angle: f64) -> Option<Self> {
        let m = 2 * order + 1;
        let len = (2 * m - 1).next_power_of_two();
        let mut kernel = vec![C::default(); len];
        kernel[0] = C::new(1., 0.);
        for k in 1..m {
            let a = (-angle * k as f64 * 0.5 + std::f64::consts::FRAC_PI_2)
                .rem_euclid(std::f64::consts::PI)
                - std::f64::consts::FRAC_PI_2;
            let v = if a.abs() < 1e-12 {
                C::new(1., 0.)
            } else {
                phase((n - 1) as f64 * a) * ((n as f64 * a).sin() / (a.sin() * n as f64))
            };
            kernel[k] = v;
            kernel[len - k] = v.conj();
        }
        let mut planner = FftPlanner::<f64>::new();
        let fwd = planner.plan_fft_forward(len);
        let inv = planner.plan_fft_inverse(len);
        fwd.process(&mut kernel);
        Some(Self {
            n,
            order,
            m,
            len,
            kernel,
            fwd,
            inv,
        })
    }
    fn multiply(&self, x: &[C], buf: &mut [C], out: &mut [C]) {
        buf.fill(C::default());
        buf[..self.m].copy_from_slice(x);
        self.fwd.process(buf);
        for (v, k) in buf.iter_mut().zip(&self.kernel) {
            *v *= *k;
        }
        self.inv.process(buf);
        for (o, &v) in out.iter_mut().zip(&buf[..self.m]) {
            *o = v / self.len as f64;
        }
    }
    fn solve(&self, rhs: &[C]) -> Option<Vec<C>> {
        if rhs.len() != self.m || rhs.iter().any(|&z| !finite(z)) {
            return None;
        }
        let dot = |a: &[C], b: &[C]| {
            a.iter()
                .zip(b)
                .map(|(&x, &y)| (x.conj() * y).re)
                .sum::<f64>()
        };
        let mut r = rhs.to_vec();
        let mut p = r.clone();
        let mut x = vec![C::default(); self.m];
        let mut q = x.clone();
        let mut buf = vec![C::default(); self.len];
        let mut rr = dot(&r, &r);
        let initial = rr;
        if !rr.is_finite() {
            return None;
        }
        if rr == 0. {
            return Some(x);
        }
        // Use a stricter internal convergence target; 1e-10 is the maximum
        // allowed relative true residual at the final verification.
        for _ in 0..200 {
            self.multiply(&p, &mut buf, &mut q);
            let pq = dot(&p, &q);
            if !(pq > 0. && pq.is_finite()) {
                return None;
            }
            let step = rr / pq;
            for i in 0..self.m {
                x[i] += p[i] * step;
                r[i] -= q[i] * step;
            }
            let next = dot(&r, &r);
            if !next.is_finite() {
                return None;
            }
            if next <= initial * 1e-24 {
                break;
            }
            let ratio = next / rr;
            for i in 0..self.m {
                p[i] = r[i] + p[i] * ratio;
            }
            rr = next;
        }
        // Never publish a recurrence residual without checking A*x-b itself.
        self.multiply(&x, &mut buf, &mut q);
        for i in 0..self.m {
            q[i] -= rhs[i];
        }
        (dot(&q, &q) <= initial * 1e-20 && x.iter().all(|&z| finite(z))).then_some(x)
    }
    fn real_coeff(&self, c: &[C]) -> Vec<f64> {
        let mut b = vec![0.; self.m];
        b[0] = c[self.order].re;
        for k in 1..=self.order {
            let z = (c[self.order + k] + c[self.order - k].conj()) * 0.5;
            b[2 * k - 1] = -2. * z.im;
            b[2 * k] = 2. * z.re;
        }
        b
    }
    fn solve_real(&self, r: &[f64]) -> Option<Vec<f64>> {
        let mut c = vec![C::default(); self.m];
        c[self.order] = C::new(r[0] / self.n as f64, 0.);
        for k in 1..=self.order {
            let z = C::new(r[2 * k], -r[2 * k - 1]) / self.n as f64;
            c[self.order + k] = z;
            c[self.order - k] = z.conj();
        }
        Some(self.real_coeff(&self.solve(&c)?))
    }
}
// RHS = DFT sampled at all actual harmonic frequencies via Bluestein CZT.
fn rhs(input: &[f64], order: usize, angle: f64) -> Option<Vec<C>> {
    let n = input.len();
    let m = 2 * order + 1;
    let len = (n + m - 1).next_power_of_two();
    if input.iter().any(|v| !v.is_finite()) {
        return None;
    }
    let mut a = vec![C::default(); len];
    let mut b = a.clone();
    for (i, &x) in input.iter().enumerate() {
        let t = i as f64;
        a[i] = phase(angle * t * (order as f64 - 0.5 * t)) * x;
        if i != 0 {
            b[len - i] = phase(0.5 * angle * t * t);
        }
    }
    for (j, x) in b.iter_mut().enumerate().take(m) {
        let t = j as f64;
        *x = phase(0.5 * angle * t * t);
    }
    let mut planner = FftPlanner::<f64>::new();
    let f = planner.plan_fft_forward(len);
    let inv = planner.plan_fft_inverse(len);
    f.process(&mut a);
    f.process(&mut b);
    for (x, y) in a.iter_mut().zip(b) {
        *x *= y;
    }
    inv.process(&mut a);
    a.truncate(m);
    for (j, x) in a.iter_mut().enumerate() {
        let t = j as f64;
        *x *= phase(-0.5 * angle * t * t) / (len as f64 * n as f64);
    }
    Some(a)
}
pub(super) struct Fit {
    pub coefficients: Vec<f64>,
    pub residual_variance: f64,
    operator: Operator,
}
impl Fit {
    pub fn inverse(&self, gradient: &[f64]) -> Option<Vec<f64>> {
        self.operator.solve_real(gradient)
    }
}
pub(super) fn fit(input: &[f64], order: usize, angle: f64) -> Option<Fit> {
    let n = input.len();
    if order == 0 || n < 2 * order + 4 || !angle.is_finite() {
        return None;
    }
    let op = Operator::new(n, order, angle)?;
    let x = op.solve(&rhs(input, order, angle)?)?;
    let b = op.real_coeff(&x);
    // Independent residual subtraction in the sample domain, avoiding
    // catastrophic cancellation when the true distortion/noise is tiny.
    let model = synthesize(&b, n, angle)?;
    let variance = input
        .iter()
        .zip(model)
        .map(|(&y, x)| (y - x).powi(2))
        .sum::<f64>()
        / (n - op.m) as f64;
    Some(Fit {
        coefficients: b,
        residual_variance: variance,
        operator: op,
    })
}

/// Synthesize a real sequence from the same complex harmonic coefficients
/// by the adjoint chirp convolution. Avoiding O(N*orders) preserves the
/// purpose of the bounded high-order solver.
pub(super) fn synthesize(coeff: &[f64], n: usize, angle: f64) -> Option<Vec<f64>> {
    let m = coeff.len();
    if n == 0 || m < 3 || m.is_multiple_of(2) || !angle.is_finite() {
        return None;
    }
    let order = (m - 1) / 2;
    let len = (n + m - 1).next_power_of_two();
    let mut a = vec![C::default(); len];
    let mut b = a.clone();
    let c = |j: usize| {
        if j == order {
            C::new(coeff[0], 0.)
        } else {
            let k = j.abs_diff(order);
            let z = C::new(coeff[2 * k], -coeff[2 * k - 1]) * 0.5;
            if j > order {
                z
            } else {
                z.conj()
            }
        }
    };
    for j in 0..m {
        let t = j as f64;
        a[j] = phase(0.5 * angle * t * t) * c(j);
        if j != 0 {
            b[len - j] = phase(-0.5 * angle * t * t);
        }
    }
    for (i, x) in b.iter_mut().enumerate().take(n) {
        let t = i as f64;
        *x = phase(-0.5 * angle * t * t);
    }
    let mut planner = FftPlanner::<f64>::new();
    let f = planner.plan_fft_forward(len);
    let inv = planner.plan_fft_inverse(len);
    f.process(&mut a);
    f.process(&mut b);
    for (x, y) in a.iter_mut().zip(b) {
        *x *= y;
    }
    inv.process(&mut a);
    let result = (0..n)
        .map(|i| {
            let t = i as f64;
            (a[i] * phase(angle * t * (0.5 * t - order as f64))).re / len as f64
        })
        .collect::<Vec<_>>();
    result.iter().all(|x| x.is_finite()).then_some(result)
}
