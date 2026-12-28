//! Local polynomial PINK response. Measurement worker
//! only: captured samples unchanged, no fabricated floor or response.
use rustfft::{num_complex::Complex64 as C, FftPlanner};
const APERTURES: [(usize, f64); 14] = [
    (4, 5.95881617881889),
    (5, 4.586893858702708),
    (7, 3.9216458250852084),
    (9, 3.7066117434809525),
    (12, 3.565678071580273),
    (16, 3.4800160508703124),
    (22, 3.4196764504606096),
    (30, 3.3811790760478315),
    (42, 3.35316774162081),
    (58, 3.3348894931276556),
    (81, 3.321779911980826),
    (113, 3.3126740803999555),
    (158, 3.3062371541995588),
    (221, 3.3016934372898072),
];
#[derive(Clone, Copy, Debug)]
pub struct LpmPoint {
    pub h: C,
    pub sigma: f64,
    pub width_db: f64,
    pub n: usize,
}
fn dot(a: &[C], b: &[C]) -> C {
    a.iter().zip(b).map(|(x, y)| x.conj() * y).sum()
}
fn estimate(x: &[C], y: &[C], center: usize, n: usize, t: f64) -> Option<LpmPoint> {
    if center < n || center + n >= x.len() || x.len() != y.len() {
        return None;
    }
    let m = 2 * n + 1;
    let mut a: [Vec<C>; 6] = std::array::from_fn(|_| Vec::with_capacity(m));
    for i in 0..m {
        let u = (i as f64 - n as f64) / n as f64;
        for j in 0..3 {
            let v = u.powi(j as i32);
            a[j].push(x[center - n + i] * v);
            a[j + 3].push(C::new(v, 0.));
        }
    }
    let mut scale = [0.; 6];
    for j in 0..6 {
        scale[j] = dot(&a[j], &a[j]).re.sqrt();
        if scale[j] <= 1e-30 {
            return None;
        }
        for v in &mut a[j] {
            *v /= scale[j];
        }
    }
    // Twice reorthogonalized MGS QR, no normal-equation squaring.
    let mut r = [[C::default(); 6]; 6];
    for j in 0..6 {
        for _ in 0..2 {
            for i in 0..j {
                let (left, right) = a.split_at_mut(j);
                let q = &left[i];
                let v = &mut right[0];
                let z = dot(q, v);
                r[i][j] += z;
                for (p, &q) in v.iter_mut().zip(q) {
                    *p -= q * z;
                }
            }
        }
        let d = dot(&a[j], &a[j]).re.sqrt();
        if d < 1e-12 || !d.is_finite() {
            return None;
        }
        r[j][j] = C::new(d, 0.);
        for v in &mut a[j] {
            *v /= d;
        }
    }
    let solve = |mut b: [C; 6]| {
        for i in (0..6).rev() {
            let z = ((i + 1)..6).map(|j| r[i][j] * b[j]).sum::<C>();
            b[i] = (b[i] - z) / r[i][i];
        }
        b
    };
    let yy = &y[center - n..=center + n];
    let qy = std::array::from_fn(|i| dot(&a[i], yy));
    let coeff = solve(qy);
    let h = coeff[0] / scale[0];
    let mut variance = 0.;
    for (i, &v) in yy.iter().enumerate() {
        let estimate = (0..6).map(|j| a[j][i] * qy[j]).sum::<C>();
        variance += (v - estimate).norm_sqr();
    }
    variance /= (m - 6) as f64;
    let mut leverage = 0.;
    for j in 0..6 {
        let mut e = [C::default(); 6];
        e[j] = C::new(1., 0.);
        leverage += solve(e)[0].norm_sqr();
    }
    let sigma = (variance * leverage).sqrt() / scale[0];
    let w = t * sigma / 2_f64.sqrt();
    let width_db = 8.686 * w / h.norm().max(1e-300);
    if !h.re.is_finite() || !h.im.is_finite() || !sigma.is_finite() || !width_db.is_finite() {
        return None;
    }
    Some(LpmPoint {
        h,
        sigma,
        width_db,
        n,
    })
}
pub fn point_raw(x: &[C], y: &[C], hz: f64) -> Option<LpmPoint> {
    if !hz.is_finite() || hz < 20. || x.len() < 128 || x.len() != y.len() {
        return None;
    }
    let k = (4. * hz).round() as usize;
    let top = ((0.06 * hz * 4.) as usize).clamp(4, 256);
    let mut best: Option<LpmPoint> = None;
    let mut lo = [f64::NEG_INFINITY; 2];
    let mut hi = [f64::INFINITY; 2];
    let mut best_abs = f64::INFINITY;
    for (n, t) in APERTURES {
        if n > top || k <= n + 40 || k + n >= x.len() - 1 {
            break;
        }
        let Some(v) = estimate(x, y, k, n, t) else {
            break;
        };
        let w = t * v.sigma / 2_f64.sqrt();
        for (j, z) in [v.h.re, v.h.im].into_iter().enumerate() {
            lo[j] = lo[j].max(z - w);
            hi[j] = hi[j].min(z + w);
        }
        if lo.iter().zip(hi).any(|(a, b)| *a > b) {
            break;
        }
        if w < best_abs {
            best_abs = w;
            best = Some(v);
        }
    }
    best
}
pub fn point(x: &[C], y: &[C], hz: f64, tail40_db: f64) -> Option<LpmPoint> {
    let v = point_raw(x, y, hz)?;
    if !tail40_db.is_finite() {
        return None;
    }
    // Narrow aperture or long tail requires the stricter uncertainty bound.
    let limit = if v.n < 6 || tail40_db > -25. {
        0.05
    } else {
        0.5
    };
    (v.width_db <= limit).then_some(v)
}
pub fn spectrum(input: &[f32]) -> Option<Vec<C>> {
    if input.is_empty() || input.iter().any(|v| !v.is_finite()) {
        return None;
    }
    let mut x = input
        .iter()
        .map(|v| C::new(*v as f64, 0.))
        .collect::<Vec<_>>();
    FftPlanner::new().plan_fft_forward(x.len()).process(&mut x);
    x.truncate(x.len() / 2 + 1);
    Some(x)
}
pub struct TailReference {
    x: Vec<C>,
    reg: f64,
    n: usize,
    rate: u32,
}
impl TailReference {
    pub fn new(pre: &[f32], rate: u32) -> Option<Self> {
        let n = 2 * rate as usize;
        if pre.len() < n {
            return None;
        }
        let x = spectrum(&pre[..n])?;
        let mut den = x.iter().map(|q| q.norm_sqr()).collect::<Vec<_>>();
        den.sort_by(f64::total_cmp);
        let reg = (den[den.len() / 2] * 1e-3).max(1e-20);
        Some(Self { x, reg, n, rate })
    }
    pub fn read(&self, post: &[f32]) -> Option<f64> {
        let n = self.n;
        let rate = self.rate;
        if post.len() < n {
            return None;
        }
        let x = &self.x;
        let reg = self.reg;
        let y = spectrum(&post[..n])?;
        let mut q = (0..=n / 2)
            .map(|j| y[j] * x[j].conj() / (x[j].norm_sqr() + reg))
            .collect::<Vec<_>>();
        for j in (1..n / 2).rev() {
            q.push(q[j].conj());
        }
        FftPlanner::new().plan_fft_inverse(n).process(&mut q);
        let p = q.iter().map(|v| v.norm_sqr()).collect::<Vec<_>>();
        let j = (0.04 * rate as f64) as usize;
        let positive = p[j..n / 2].iter().sum::<f64>();
        let negative = p[n / 2..n - j].iter().sum::<f64>();
        let total = p.iter().sum::<f64>();
        Some(10. * ((positive - negative).max(1e-30) / total.max(1e-30)).log10())
    }
}
#[cfg(test)]
pub fn tail40(pre: &[f32], post: &[f32], rate: u32) -> Option<f64> {
    TailReference::new(pre, rate)?.read(post)
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn exact_complex_gain_and_unknown_tail() {
        let x = (0..1000)
            .map(|k| C::new((1.37 * k as f64).sin(), (2.43 * k as f64).cos()))
            .collect::<Vec<_>>();
        let h = C::new(0.7, -0.2);
        let y = x.iter().map(|z| *z * h).collect::<Vec<_>>();
        for f in [20., 31.5, 63., 100., 200.] {
            let p = point(&x, &y, f, -100.).expect("exact coherent gain");
            assert!((p.h - h).norm() < 1e-10);
        }
    }
}
