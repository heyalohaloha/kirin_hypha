//! Distortion-specific settling. The gain contract remains in settle.rs.
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Nine {
    Single { value: f64, low: f64, high: f64 },
    RepeatRange { low: f64, high: f64 },
    NoiseRange { low: f64, high: f64 },
    NotMeasured,
    NotSettled,
}
/// The three independent takes are read at corresponding local windows.
/// Average power, never dB or independently selected maxima. Standard
/// uncertainty propagates through the exact power average.
pub fn nine(v: [[f64; 3]; 3], s: [[f64; 3]; 3], hop: f64) -> Nine {
    series(
        v.each_ref().map(|x| &x[..]),
        s.each_ref().map(|x| &x[..]),
        hop,
    )
}
/// Full chronological windows from three independent acquisitions, aligned
/// at the last complete window; only the final window supplies a scalar.
pub fn series(v: [&[f64]; 3], s: [&[f64]; 3], hop: f64) -> Nine {
    let n = v[0].len();
    if n < 3
        || !hop.is_finite()
        || hop <= 0.
        || v.iter()
            .any(|x| x.len() != n || x.iter().any(|x| !x.is_finite()))
        || s.iter()
            .any(|x| x.len() != n || x.iter().any(|x| !x.is_finite() || *x < 0.))
    {
        return Nine::NotMeasured;
    }
    let mut mean = Vec::with_capacity(n);
    let mut sigma = Vec::with_capacity(n);
    let mut repeat = false;
    let mut low = f64::INFINITY;
    let mut high = f64::NEG_INFINITY;
    for j in 0..n {
        let col = v.map(|x| x[j]);
        let a = col.into_iter().fold(f64::INFINITY, f64::min);
        let b = col.into_iter().fold(f64::NEG_INFINITY, f64::max);
        let ss = s.map(|x| x[j]).into_iter().fold(0., f64::max);
        repeat |= b - a > 0.05 + 4.8 * ss + 4. * f64::EPSILON * a.abs().max(b.abs()).max(1.);
        if j + 3 >= n {
            low = low.min(a);
            high = high.max(b);
        }
        let p = col.map(|db| 10_f64.powf((db - b) / 10.));
        let sum = p.iter().sum::<f64>();
        if !sum.is_finite() || sum <= 0. {
            return Nine::NotMeasured;
        }
        mean.push(b + 10. * (sum / 3.).log10());
        sigma.push(
            (0..3)
                .map(|i| (p[i] / sum * s[i][j]).powi(2))
                .sum::<f64>()
                .sqrt(),
        );
    }
    let last = n - 1;
    let width = 3. * sigma[last];
    let endpoint = ((mean[last] - mean[0]).abs() - 3. * sigma[0].hypot(sigma[last])).max(0.) * 5.
        / (last as f64 * hop);
    let center = last as f64 / 2.;
    let xx = (0..n).map(|j| (j as f64 - center).powi(2)).sum::<f64>();
    let slope = (0..n).map(|j| (j as f64 - center) * mean[j]).sum::<f64>() / xx;
    let slope_sigma = (0..n)
        .map(|j| ((j as f64 - center) / xx * sigma[j]).powi(2))
        .sum::<f64>()
        .sqrt();
    let fallback = endpoint.max((slope.abs() - 3. * slope_sigma).max(0.) * 5. / hop);
    let rest = two_component_rest(&mean, &sigma, hop).unwrap_or(fallback);
    let recent = &mean[n - 3..];
    if 2. * rest > 0.5
        || recent.iter().copied().fold(f64::NEG_INFINITY, f64::max)
            - recent.iter().copied().fold(f64::INFINITY, f64::min)
            > 0.5
    {
        return Nine::NotSettled;
    }
    if repeat {
        return Nine::RepeatRange { low, high };
    }
    if width <= 0.10 {
        let last = v.map(|q| q[last]);
        return Nine::Single {
            value: mean[n - 1],
            low: last.into_iter().fold(f64::INFINITY, f64::min),
            high: last.into_iter().fold(f64::NEG_INFINITY, f64::max),
        };
    }
    let low = low - width;
    let high = high + width;
    if high - low <= 1. {
        Nine::NoiseRange { low, high }
    } else {
        Nine::NotMeasured
    }
}

/// Supervisor 2026-12-23: separated fast exponential and slow linear tail
/// only when all three last differences are independently resolved and
/// decrease in magnitude in one direction. Otherwise retain the old estimate.
fn two_component_rest(mean: &[f64], sigma: &[f64], hop: f64) -> Option<f64> {
    let n = mean.len();
    if n < 4 || sigma.len() != n {
        return None;
    }
    let m = &mean[n - 4..];
    let u = &sigma[n - 4..];
    let d = [m[1] - m[0], m[2] - m[1], m[3] - m[2]];
    let [d1, d2, d3] = d;
    if !(d.iter().all(|v| *v > 0.) || d.iter().all(|v| *v < 0.))
        || !(d1.abs() > d2.abs() && d2.abs() > d3.abs())
        || d.iter()
            .zip(u.windows(2))
            .any(|(&v, w)| v.abs() <= 3. * w[0].hypot(w[1]))
    {
        return None;
    }
    let den = d1 + d3 - 2. * d2;
    let num = d1 * d3 - d2 * d2;
    if den == 0. || !den.is_finite() {
        return None;
    }
    let slow = num / den;
    let fast = d3 - slow;
    let predecessor = d2 - slow;
    if predecessor == 0. {
        return None;
    }
    let ratio = fast / predecessor;
    if !(ratio > 0. && ratio < 1.) {
        return None;
    }
    // The differences share window values: propagate gradients back to
    // the four independent window means rather than pretend difference
    // errors are independent.
    let den2 = den * den;
    let g1 = (d3 * den - num) / den2;
    let g2 = (-2. * d2 * den + 2. * num) / den2;
    let g3 = (d1 * den - num) / den2;
    let gradients = [-g1, g1 - g2, g2 - g3, g3];
    let sd = gradients
        .iter()
        .zip(u)
        .map(|(&g, &v)| (g * v).powi(2))
        .sum::<f64>()
        .sqrt();
    let rest = slow.abs().max(sd) * 5. / hop + fast.abs() * ratio / (1. - ratio);
    (rest.is_finite() && rest >= 0.).then_some(rest)
}

pub fn power_mean_db(v: [f64; 3]) -> Option<f64> {
    if !v.iter().all(|x| x.is_finite()) {
        return None;
    }
    let max = v.into_iter().fold(f64::NEG_INFINITY, f64::max);
    let p = v
        .into_iter()
        .map(|x| 10_f64.powf((x - max) / 10.))
        .sum::<f64>()
        / 3.;
    Some(max + 10. * p.log10())
}

/// File, COPY and UI share these already outward-rounded endpoints.
pub fn outward(low: f64, high: f64) -> Option<[f64; 2]> {
    if !low.is_finite() || !high.is_finite() || low >= high {
        return None;
    }
    Some([(low * 100.).floor() / 100., (high * 100.).ceil() / 100.])
}
