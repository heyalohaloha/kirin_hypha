//! A joint local sinusoidal fit for the final settled value.
//! Non-RT. No stimulus extension, no state persisted here.
pub const fn harmonic_capture_frames(rate: u32) -> u32 {
    if rate > 96000 {
        262144
    } else if rate > 48000 {
        131072
    } else {
        65536
    }
}
pub fn temporal_window_samples(frames: usize, fs: f64, hz: f64) -> Option<usize> {
    if !fs.is_finite() || !hz.is_finite() || fs <= 0. || hz <= 0. || hz >= fs / 2. {
        return None;
    }
    let cycles = (0.15 * hz).ceil().max(2.);
    let n = (cycles * fs / hz).ceil() as usize;
    let tail = temporal_tail_samples(fs);
    let valid = frames.checked_sub(tail + temporal_lead_samples(fs))?;
    (n >= 4 && n <= valid / 3).then_some(n)
}
pub(super) fn temporal_lead_samples(fs: f64) -> usize {
    (fs * 0.15).ceil() as usize
}
/// Number of complete windows between the independent lead and tail guards.
pub fn temporal_window_count(frames: usize, fs: f64, width: usize) -> Option<usize> {
    if width == 0 || !fs.is_finite() || fs <= 0. {
        return None;
    }
    Some(frames.checked_sub(temporal_lead_samples(fs) + temporal_tail_samples(fs))? / width)
}
pub(super) fn temporal_tail_samples(fs: f64) -> usize {
    (fs * 0.1).ceil() as usize
}

#[derive(Clone, Debug, PartialEq)]
pub struct LocalPower {
    pub fundamental_db: f64,
    pub thd_db: Option<f64>,
    pub sigma_fundamental_db: f64,
    pub sigma_thd_db: Option<f64>,
}

/// Each window's output harmonic power is fitted jointly with DC and every
/// harmonic below Nyquist. Finite nonintegral sample boundaries do not leak
/// a large carrier into the small distortion estimate.
pub(super) fn fit_details(input: &[f64], fs: f64, hz: f64) -> Option<(LocalPower, Vec<f64>)> {
    let (p, c, _) = fit_with_orders(input, fs, hz, 0)?;
    Some((p, c))
}
pub(super) fn fit_with_orders(
    input: &[f64],
    fs: f64,
    hz: f64,
    requested: usize,
) -> Option<(LocalPower, Vec<f64>, Vec<Option<f64>>)> {
    let n = input.len();
    let order = ((fs * 0.5 / hz).ceil() as usize).checked_sub(1)?;
    if n < 2 * order + 4 || order == 0 {
        return None;
    }
    let m = 2 * order + 1;
    let angle = 2. * std::f64::consts::PI * hz / fs;
    if order > 128 {
        let high = super::harmonic_ls_operator::fit(input, order, angle)?;
        let result = summarize(
            &high.coefficients,
            high.residual_variance,
            |r| high.inverse(r),
            fs,
            hz,
        )?;
        let per_order = order_uncertainties(
            &high.coefficients,
            high.residual_variance,
            |r| high.inverse(r),
            requested,
        );
        return Some((result, high.coefficients, per_order));
    }
    let sums = |k: i32| -> (f64, f64) {
        if k == 0 {
            return (n as f64, 0.);
        }
        let a = angle * f64::from(k) * 0.5;
        let a = (a + std::f64::consts::PI * 0.5).rem_euclid(std::f64::consts::PI)
            - std::f64::consts::PI * 0.5;
        if a.abs() < 1e-12 {
            return (n as f64, 0.);
        }
        let ratio = (n as f64 * a).sin() / a.sin();
        let phase = (n - 1) as f64 * a;
        (ratio * phase.cos(), ratio * phase.sin())
    };
    let mut gram = vec![0.; m * m];
    for i in 0..m {
        for j in 0..=i {
            let v = if i == 0 && j == 0 {
                n as f64
            } else if j == 0 {
                let (c, s) = sums(i.div_ceil(2) as i32);
                if i % 2 == 1 {
                    s
                } else {
                    c
                }
            } else {
                let a = i.div_ceil(2) as i32;
                let b = j.div_ceil(2) as i32;
                let (cm, sm) = sums(a - b);
                let (cp, sp) = sums(a + b);
                match (i % 2, j % 2) {
                    (1, 1) => 0.5 * (cm - cp),
                    (0, 0) => 0.5 * (cm + cp),
                    (1, 0) => 0.5 * (sp + sm),
                    _ => 0.5 * (sp - sm),
                }
            };
            gram[i * m + j] = v;
            gram[j * m + i] = v;
        }
    }
    let mut rhs = vec![0.; m];
    let mut yy = 0.;
    for (i, &v) in input.iter().enumerate() {
        if !v.is_finite() {
            return None;
        }
        rhs[0] += v;
        yy += v * v;
        let (s, c) = (angle * i as f64).sin_cos();
        let (mut sh, mut ch) = (s, c);
        for k in 1..=order {
            rhs[2 * k - 1] += v * sh;
            rhs[2 * k] += v * ch;
            (sh, ch) = (sh * c + ch * s, ch * c - sh * s);
        }
    }
    // Cholesky of the finite Gram matrix; reject rank/conditioning failures.
    let mut l = vec![0.; m * m];
    for i in 0..m {
        for j in 0..=i {
            let v = gram[i * m + j] - (0..j).map(|k| l[i * m + k] * l[j * m + k]).sum::<f64>();
            if i == j {
                if !v.is_finite() || v < 1e-8 * n as f64 {
                    return None;
                }
                l[i * m + j] = v.sqrt();
            } else {
                l[i * m + j] = v / l[j * m + j];
            }
        }
    }
    let solve = |r: &[f64]| {
        let mut b = r.to_vec();
        for i in 0..m {
            b[i] = (b[i] - (0..i).map(|j| l[i * m + j] * b[j]).sum::<f64>()) / l[i * m + i];
        }
        for i in (0..m).rev() {
            b[i] = (b[i] - ((i + 1)..m).map(|j| l[j * m + i] * b[j]).sum::<f64>()) / l[i * m + i];
        }
        b
    };
    let b = solve(&rhs);
    let variance =
        (yy - rhs.iter().zip(&b).map(|(a, b)| a * b).sum::<f64>()).max(0.) / (n - m) as f64;
    let result = summarize(&b, variance, |r| Some(solve(r)), fs, hz)?;
    let per_order = order_uncertainties(&b, variance, |r| Some(solve(r)), requested);
    Some((result, b, per_order))
}
fn order_uncertainties(
    b: &[f64],
    variance: f64,
    solve: impl Fn(&[f64]) -> Option<Vec<f64>>,
    request: usize,
) -> Vec<Option<f64>> {
    let order = (b.len() - 1) / 2;
    let p = b[1].powi(2) + b[2].powi(2);
    (2..=order.min(request + 1))
        .map(|k| {
            let q = b[2 * k - 1].powi(2) + b[2 * k].powi(2);
            if p <= 1e-30 || q <= p * 1e-30 || !q.is_finite() {
                return None;
            }
            let mut g = vec![0.; b.len()];
            g[1] = -2. * b[1] / p;
            g[2] = -2. * b[2] / p;
            g[2 * k - 1] = 2. * b[2 * k - 1] / q;
            g[2 * k] = 2. * b[2 * k] / q;
            let cov = solve(&g)?;
            let sigma = (10. / 10_f64.ln())
                * (g.iter().zip(cov).map(|(&u, v)| u * v).sum::<f64>() * variance)
                    .max(0.)
                    .sqrt();
            sigma.is_finite().then_some(sigma)
        })
        .collect()
}

fn summarize(
    b: &[f64],
    variance: f64,
    solve: impl Fn(&[f64]) -> Option<Vec<f64>>,
    _fs: f64,
    hz: f64,
) -> Option<LocalPower> {
    let m = b.len();
    let order = (m - 1) / 2;
    let p = b[1].powi(2) + b[2].powi(2);
    if p <= 1e-30 || !p.is_finite() {
        return None;
    }
    let upper = order.min((20000. / hz).floor() as usize);
    let q = (2..=upper)
        .map(|k| b[2 * k - 1].powi(2) + b[2 * k].powi(2))
        .sum::<f64>();
    let sigma = |gradient: &[f64]| {
        let cov = solve(gradient)?;
        let v = gradient.iter().zip(&cov).map(|(a, b)| a * b).sum::<f64>() * variance;
        Some((10. / 10_f64.ln()) * v.max(0.).sqrt())
    };
    let mut g = vec![0.; m];
    g[1] = 2. * b[1] / p;
    g[2] = 2. * b[2] / p;
    let s = sigma(&g)?;
    let (thd, sq) = if q > p * 1e-30 && q.is_finite() {
        g[1] = -g[1];
        g[2] = -g[2];
        for k in 2..=upper {
            g[2 * k - 1] = 2. * b[2 * k - 1] / q;
            g[2 * k] = 2. * b[2 * k] / q;
        }
        (Some(10. * (q / p).log10()), Some(sigma(&g)?))
    } else {
        (None, None)
    };
    Some(LocalPower {
        fundamental_db: 10. * (p * 0.5).log10(),
        thd_db: thd,
        sigma_fundamental_db: s,
        sigma_thd_db: sq,
    })
}

fn fit(input: &[f64], fs: f64, hz: f64) -> Option<LocalPower> {
    fit_details(input, fs, hz).map(|x| x.0)
}

pub fn three_windows(post: &[f64], fs: f64, hz: f64) -> Option<[LocalPower; 3]> {
    let w = temporal_window_samples(post.len(), fs, hz)?;
    let end = post.len() - temporal_tail_samples(fs);
    let s = end - 3 * w;
    Some([
        fit(&post[s..s + w], fs, hz)?,
        fit(&post[s + w..s + 2 * w], fs, hz)?,
        fit(&post[s + 2 * w..end], fs, hz)?,
    ])
}

#[derive(Clone, Debug, PartialEq)]
pub struct TemporalEvidence {
    pub coarse: [LocalPower; 3],
    pub local: Vec<LocalPower>,
    /// Overlapped 25 ms (or one cycle) windows over the last three windows.
    /// A faster motion averages to the same value in each settled window.
    pub short: Vec<LocalPower>,
    pub interval: f64,
    pub sideband_moved: bool,
}
pub fn evidence(post: &[f64], fs: f64, hz: f64) -> Option<TemporalEvidence> {
    let w = temporal_window_samples(post.len(), fs, hz)?;
    let n = w; // no one-cycle or sub-150 ms assertion in the settled-value proof
    if n < 4 || n > w {
        return None;
    }
    let coarse = three_windows(post, fs, hz)?;
    let first = temporal_lead_samples(fs);
    let end = post.len() - temporal_tail_samples(fs);
    let count = end.checked_sub(first)? / n;
    if count < 3 {
        return None;
    }
    let start = end - count * n;
    let mut local = Vec::with_capacity(count);
    for j in 0..count {
        let k = start + j * n;
        local.push(fit(&post[k..k + n], fs, hz)?);
    }
    let short = short_windows(post, fs, hz, w)?;
    let k = (hz * post.len() as f64 / fs).round() as usize;
    let coherent = (hz - k as f64 * fs / post.len() as f64).abs() <= 1e-9 * hz;
    let sideband_moved = if coherent {
        super::sideband_temporal::coherent_sidebands(post, fs, k).is_some_and(|q| {
            q.low_carrier_ambiguous || q.fundamental_width_db > 0.1 || q.weighted_thd_width_db > 0.5
        })
    } else {
        false
    };
    Some(TemporalEvidence {
        coarse,
        local,
        short,
        interval: w as f64 / fs,
        sideband_moved,
    })
}
fn short_windows(post: &[f64], fs: f64, hz: f64, w: usize) -> Option<Vec<LocalPower>> {
    let n = ((hz * 0.025).ceil().max(1.) * fs / hz).round() as usize;
    if n < 4 || n > w {
        return None;
    }
    let s = post.len() - temporal_tail_samples(fs) - 3 * w;
    let stride = (n / 2).max(1);
    let mut short = Vec::new();
    for j in 0..3 {
        for i in 0..=(w - n).div_ceil(stride) {
            let k = s + j * w + (i * stride).min(w - n);
            short.push(fit(&post[k..k + n], fs, hz)?);
        }
    }
    Some(short)
}
fn local_moved(x: &TemporalEvidence) -> bool {
    windows_moved(&x.local) || short_moved(x)
}
/// The short windows only ever withdraw a single value.
pub fn short_moved(x: &TemporalEvidence) -> bool {
    windows_moved(&x.short)
}
fn windows_moved(windows: &[LocalPower]) -> bool {
    let bounds = |v: Vec<(f64, f64)>, limit: f64| {
        let min = v.iter().map(|a| a.0).fold(f64::INFINITY, f64::min);
        let max = v.iter().map(|a| a.0).fold(f64::NEG_INFINITY, f64::max);
        let sigma = v.iter().map(|a| a.1).fold(0., f64::max);
        max - min > limit + 6.4 * sigma
    };
    bounds(
        windows
            .iter()
            .map(|v| (v.fundamental_db, v.sigma_fundamental_db))
            .collect(),
        0.05,
    ) || bounds(
        windows
            .iter()
            .filter_map(|v| Some((v.thd_db?, v.sigma_thd_db?)))
            .collect(),
        0.5,
    )
}
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum TemporalVerdict {
    TooShort,
    Insufficient,
    SingleAllowed,
    NotSettled,
    Moved,
    Varying { low: f64, high: f64 },
    NoiseRange { low: f64, high: f64 },
}

/// Could the last of three windows still be more than 0.1 dB from where it
/// ends? Steps no larger than their own noise (or arithmetic rounding) have no
/// direction, so only the slope bound speaks for them.
pub(super) fn uncertainty(v: [f64; 3], s: [f64; 3], h: f64) -> bool {
    // Arithmetic rounding of the fit.
    const ROUNDING_DB: f64 = 1e-9;
    // What a reading can resolve: exact repeats (sigma 0) of 16 bit audio move ~2e-6 dB.
    const READING_FLOOR_DB: f64 = 1e-3;
    // THD is a ratio, so it moves no more than the fundamental; one distortion number allows 0.1 dB.
    const LINE_DB: f64 = 0.1;
    let d1 = v[1] - v[0];
    let d2 = v[2] - v[1];
    let wide1 = (3. * s[0].hypot(s[1])).max(ROUNDING_DB);
    let noise2 = 3. * s[1].hypot(s[2]);
    let slope = (d2.abs() + noise2) * 5. / h;
    // A straight motion is still bounded by `slope` below.
    let r = if d2.abs() <= noise2.max(ROUNDING_DB)
        || (d1.abs() <= READING_FLOOR_DB && d2.abs() <= READING_FLOOR_DB)
    {
        0.
    } else if d1.abs() <= wide1 {
        f64::INFINITY
    } else {
        let q = d2 / d1;
        if q <= 0. {
            0.
        } else if q < 1. {
            d2.abs() * q / (1. - q)
        } else {
            f64::INFINITY
        }
    };
    2. * slope.max(r) > LINE_DB
}

/// Three independent verified acquisitions required by the caller.
/// Values here only decide whether a whole-take result is admissible.
pub fn verdict(takes: [[LocalPower; 3]; 3], h: f64) -> TemporalVerdict {
    if !h.is_finite() || h < 0.08 {
        return TemporalVerdict::TooShort;
    }
    let mut all_vote = true;
    let mut unsettled = false;
    let (mut low, mut high) = (f64::INFINITY, f64::NEG_INFINITY);
    let mut values = [[0.; 3]; 3];
    let mut sigmas = [[0.; 3]; 3];
    for (idx, group) in takes.into_iter().enumerate() {
        let f = group.each_ref().map(|x| x.fundamental_db);
        let fs = group.each_ref().map(|x| x.sigma_fundamental_db);
        let [Some(a), Some(b), Some(c)] = group.each_ref().map(|x| x.thd_db) else {
            return TemporalVerdict::Insufficient;
        };
        let [Some(sa), Some(sb), Some(sc)] = group.each_ref().map(|x| x.sigma_thd_db) else {
            return TemporalVerdict::Insufficient;
        };
        let t = [a, b, c];
        let ts = [sa, sb, sc];
        if !f
            .iter()
            .chain(&fs)
            .chain(&t)
            .chain(&ts)
            .all(|x| x.is_finite())
        {
            return TemporalVerdict::Insufficient;
        }
        let vote =
            (0..2).any(|i| (t[i + 1] - t[i]).abs() > 0.5_f64.max(3. * ts[i].hypot(ts[i + 1])));
        all_vote &= vote;
        values[idx] = t;
        sigmas[idx] = ts;
        unsettled |= uncertainty(f, fs, h);
        low = low.min(a).min(b).min(c);
        high = high.max(a).max(b).max(c);
    }
    if all_vote {
        TemporalVerdict::Varying { low, high }
    } else if unsettled {
        TemporalVerdict::NotSettled
    } else {
        use super::distortion_settlement::{nine, Nine};
        match nine(values, sigmas, h) {
            Nine::Single { .. } => TemporalVerdict::SingleAllowed,
            Nine::RepeatRange { low, high } => TemporalVerdict::Varying { low, high },
            Nine::NoiseRange { low, high } => TemporalVerdict::NoiseRange { low, high },
            Nine::NotMeasured => TemporalVerdict::Insufficient,
            Nine::NotSettled => TemporalVerdict::NotSettled,
        }
    }
}

pub fn deterministic_repeat(evidence: &mut TemporalEvidence) {
    for p in evidence.coarse.iter_mut().chain(evidence.local.iter_mut()) {
        p.sigma_fundamental_db = 0.;
        if p.sigma_thd_db.is_some() {
            p.sigma_thd_db = Some(0.);
        }
    }
}
pub fn evidence_verdict(takes: [TemporalEvidence; 3]) -> TemporalVerdict {
    let h = takes[0].interval;
    if !takes.iter().all(|v| v.interval == h) {
        return TemporalVerdict::Insufficient;
    }
    let moved = takes.iter().any(|x| local_moved(x) || x.sideband_moved);
    let full: [Vec<f64>; 3] = takes
        .each_ref()
        .map(|t| t.local.iter().filter_map(|p| p.thd_db).collect());
    let sig: [Vec<f64>; 3] = takes
        .each_ref()
        .map(|t| t.local.iter().filter_map(|p| p.sigma_thd_db).collect());
    if (0..3).any(|j| full[j].len() != takes[j].local.len() || sig[j].len() != full[j].len()) {
        return TemporalVerdict::Insufficient;
    }
    let v = verdict(takes.map(|v| v.coarse), h);
    use super::distortion_settlement::{series, Nine};
    match series(
        full.each_ref().map(|x| x.as_slice()),
        sig.each_ref().map(|x| x.as_slice()),
        h,
    ) {
        Nine::NotSettled => TemporalVerdict::NotSettled,
        Nine::NotMeasured => TemporalVerdict::Insufficient,
        Nine::RepeatRange { low, high } => TemporalVerdict::Varying { low, high },
        Nine::NoiseRange { low, high } => TemporalVerdict::NoiseRange { low, high },
        Nine::Single { .. } => {
            if v == TemporalVerdict::SingleAllowed && moved {
                TemporalVerdict::Moved
            } else {
                v
            }
        }
    }
}

#[cfg(test)]
#[path = "harmonic_temporal_tests.rs"]
mod tests;
