//! Local joint carrier/product projection. This does not replace the full
//! IMD observation, source-floor check, or independent physical receipt.
use super::intermodulation::ImdRecipe;
#[derive(Clone, Copy, Debug)]
struct Read {
    db: f64,
    sigma: f64,
    component_db: [f64; 4],
}
fn fit(post: &[f64], fs: f64, freq: &[f64], smpte: bool) -> Option<Read> {
    fit_with(post, fs, freq, smpte, false)
}
/// `residual`: a short window of the motion guard, too short to separate the
/// lattice lines, so everything the fit leaves over counts as uncertainty.
fn fit_with(post: &[f64], fs: f64, freq: &[f64], smpte: bool, residual: bool) -> Option<Read> {
    let n = post.len();
    let m = 1 + 2 * freq.len();
    if n <= m
        || freq.len() < 3
        || freq
            .iter()
            .any(|&f| !f.is_finite() || f <= 0. || f >= fs / 2.)
    {
        return None;
    }
    let sum = |f: f64| {
        let t = (std::f64::consts::PI * f / fs + std::f64::consts::FRAC_PI_2)
            .rem_euclid(std::f64::consts::PI)
            - std::f64::consts::FRAC_PI_2;
        if t.abs() < 1e-13 {
            return (n as f64, 0.);
        }
        let s = (n as f64 * t).sin() / t.sin();
        let p = (n - 1) as f64 * t;
        (s * p.cos(), s * p.sin())
    };
    let mut g = vec![0.; m * m];
    let mut rhs = vec![0.; m];
    for i in 0..m {
        for j in 0..=i {
            let v = if i == 0 && j == 0 {
                n as f64
            } else if j == 0 {
                let (c, s) = sum(freq[(i - 1) / 2]);
                if i % 2 == 1 {
                    s
                } else {
                    c
                }
            } else {
                let (a, b) = (freq[(i - 1) / 2], freq[(j - 1) / 2]);
                let (cm, sm) = sum(a - b);
                let (cp, sp) = sum(a + b);
                match (i % 2, j % 2) {
                    (1, 1) => 0.5 * (cm - cp),
                    (0, 0) => 0.5 * (cm + cp),
                    (1, 0) => 0.5 * (sp + sm),
                    _ => 0.5 * (sp - sm),
                }
            };
            g[i * m + j] = v;
            g[j * m + i] = v;
        }
    }
    for (i, &v) in post.iter().enumerate() {
        if !v.is_finite() {
            return None;
        }
        rhs[0] += v;
        for (j, &f) in freq.iter().enumerate() {
            let (s, c) = (std::f64::consts::TAU * f * i as f64 / fs).sin_cos();
            rhs[2 * j + 1] += v * s;
            rhs[2 * j + 2] += v * c;
        }
    }
    let mut l = vec![0.; m * m];
    for i in 0..m {
        for j in 0..=i {
            let v = g[i * m + j] - (0..j).map(|k| l[i * m + k] * l[j * m + k]).sum::<f64>();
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
    let base = if smpte { 20. } else { 1000. };
    let cycles = base * n as f64 / fs;
    let coherent = (cycles - cycles.round()).abs() < 1e-9 && cycles >= 2.;
    let variance = if residual {
        let yy = post.iter().map(|v| v * v).sum::<f64>();
        (yy - rhs.iter().zip(&b).map(|(a, b)| a * b).sum::<f64>()).max(0.) / (n - m) as f64
    } else if coherent {
        // All deterministic products of these carriers lie on the common
        // frequency lattice, including products not used by the displayed
        // metric. They must not be counted as stochastic uncertainty.
        let k = cycles.round() as usize;
        let mut z = post
            .iter()
            .map(|&v| rustfft::num_complex::Complex64::new(v, 0.))
            .collect::<Vec<_>>();
        rustfft::FftPlanner::<f64>::new()
            .plan_fft_forward(n)
            .process(&mut z);
        let mut sum = 0.;
        let mut bins = 0;
        for (i, v) in z.iter().enumerate() {
            let harmonic = i.is_multiple_of(k) || (n - i).is_multiple_of(k);
            if !harmonic {
                sum += v.norm_sqr();
                bins += 1;
            }
        }
        if bins <= m {
            return None;
        }
        sum / (n as f64 * bins as f64)
    } else {
        // Noncoherent unknown deterministic lines cannot be treated as noise.
        return None;
    };
    let db_of = |coef: &[f64]| -> Option<f64> {
        let amp = (0..freq.len())
            .map(|j| coef[2 * j + 1].hypot(coef[2 * j + 2]))
            .collect::<Vec<_>>();
        let refamp = if smpte { amp[1] } else { amp[0] + amp[1] };
        if refamp <= 1e-15 {
            return None;
        }
        let ratio = if smpte {
            // Same ±5 lower-carrier sideband envelope definition as the
            // full production SMPTE reading; phase modulation alone is not IMD.
            let z =
                |j: usize| rustfft::num_complex::Complex64::new(coef[2 * j + 2], -coef[2 * j + 1]);
            let mut e = 0.;
            let mut c = [rustfft::num_complex::Complex64::default(); 2];
            for k in 0..256 {
                let angle = std::f64::consts::TAU * k as f64 / 256.;
                let mut u = z(1);
                for j in 2..freq.len() {
                    let h = (freq[j] - freq[1]) / freq[0];
                    u += z(j) * rustfft::num_complex::Complex64::from_polar(1., h * angle);
                }
                let value = u.norm();
                e += value;
                for h in 1..=2 {
                    c[h - 1] +=
                        rustfft::num_complex::Complex64::from_polar(value, -(h as f64) * angle);
                }
            }
            if e <= 0. {
                return None;
            }
            2. * c[0].norm().hypot(c[1].norm()) / e
        } else {
            amp[2..].iter().sum::<f64>() / refamp
        };
        (ratio > 1e-15 && ratio.is_finite()).then(|| 20. * ratio.log10())
    };
    let db = db_of(&b)?;
    let mut d = vec![0.; m];
    for j in 1..m {
        let delta = (b[j].abs() * 1e-6).max(1e-9);
        let mut x = b.clone();
        x[j] += delta;
        let hi = db_of(&x)?;
        x[j] -= 2. * delta;
        let lo = db_of(&x)?;
        d[j] = (hi - lo) / (2. * delta);
    }
    let inv = solve(&d);
    let s = (d.iter().zip(&inv).map(|(a, b)| a * b).sum::<f64>() * variance)
        .max(0.)
        .sqrt();
    let reference = if smpte {
        b[3].hypot(b[4])
    } else {
        b[1].hypot(b[2]) + b[3].hypot(b[4])
    };
    let indices: &[usize] = if smpte { &[5, 6, 7, 8] } else { &[2, 3, 4] };
    let mut component_db = [f64::NEG_INFINITY; 4];
    for (slot, &j) in indices.iter().enumerate() {
        component_db[slot] = 20. * (b[2 * j + 1].hypot(b[2 * j + 2]) / reference).log10();
    }
    (db.is_finite() && s.is_finite()).then_some(Read {
        db,
        sigma: s,
        component_db,
    })
}
/// Overlapped short windows over the last three windows. A motion faster than
/// the settled windows averages to the same value in each of them, so these
/// only ever withdraw a single value.
struct Motion {
    voted: bool,
    moved: bool,
    low: f64,
    high: f64,
}
fn short_motion(
    last: &[f64],
    fs: f64,
    freq: &[f64],
    smpte: bool,
    base: f64,
    limit: f64,
) -> Option<Motion> {
    let w = last.len() / 3;
    let local = ((base * 0.025).ceil().max(1.) * fs / base).round() as usize;
    if local == 0 || local > w {
        return None;
    }
    let stride = if smpte { (local / 2).max(1) } else { local };
    let mut values = Vec::new();
    for i in 0..3 {
        for j in 0..=(w - local).div_ceil(stride) {
            let a = i * w + (j * stride).min(w - local);
            values.push(fit_with(&last[a..a + local], fs, freq, smpte, true)?);
        }
    }
    let low = values.iter().map(|x| x.db).fold(f64::INFINITY, f64::min);
    let high = values
        .iter()
        .map(|x| x.db)
        .fold(f64::NEG_INFINITY, f64::max);
    let sigma = values.iter().map(|x| x.sigma).fold(0., f64::max);
    Some(Motion {
        voted: values
            .windows(2)
            .any(|p| (p[1].db - p[0].db).abs() > limit.max(3. * p[1].sigma.hypot(p[0].sigma))),
        moved: high - low > limit + 6.4 * sigma,
        low,
        high,
    })
}
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum ImdTemporal {
    SingleAllowed,
    Varying,
    NoiseRange,
    Moved,
    Unsettled,
    TooShort,
    Insufficient,
}
/// The last of the same three local windows is the settled measurement.
/// The coherent source/floor check remains a qualification, not the displayed
/// scalar. When its observed value disagrees with the common local LS fit,
/// refuse to invent an above-floor reading. No full-take value can leak here.
pub fn settled_last_read(
    pre: &[f64],
    post: &[f64],
    fs: f64,
    recipe: ImdRecipe,
) -> Option<super::intermodulation::Imd> {
    settled_window_read(pre, post, fs, recipe, 2)
}
pub fn settled_window_read(
    pre: &[f64],
    post: &[f64],
    fs: f64,
    recipe: ImdRecipe,
    slot: usize,
) -> Option<super::intermodulation::Imd> {
    if slot > 2 {
        return None;
    }
    use super::harmonics::Level;
    let (base, freq, smpte) = match recipe {
        ImdRecipe::Smpte => (
            20.,
            vec![
                60., 7000., 6700., 6760., 6820., 6880., 6940., 7060., 7120., 7180., 7240., 7300.,
            ],
            true,
        ),
        ImdRecipe::Difference => (1000., vec![19000., 20000., 1000., 18000., 21000.], false),
    };
    if pre.len() != post.len() || !fs.is_finite() || fs <= 0. {
        return None;
    }
    let w = super::harmonic_temporal::temporal_window_samples(post.len(), fs, base)?;
    let end = post.len() - super::harmonic_temporal::temporal_tail_samples(fs) - (2 - slot) * w;
    let start = end - w;
    let bin = |hz: f64| -> Option<usize> {
        let k = hz * w as f64 / fs;
        ((k - k.round()).abs() < 1e-9).then_some(k.round() as usize)
    };
    let mut qualified = super::intermodulation::analyze_imd_above_pre(
        &pre[start..end],
        &post[start..end],
        fs,
        [bin(freq[0])?, bin(freq[1])?],
        recipe,
    )
    .ok()?;
    if matches!(qualified.total_db, Level::BelowFloor)
        && qualified
            .components
            .iter()
            .all(|c| matches!(c.relative_db, Level::BelowFloor))
    {
        return Some(qualified);
    }
    let fitted = fit(&post[start..end], fs, &freq, smpte)?;
    let update = |flag: &mut Level, value: f64| -> Option<()> {
        if let Level::ObservedDb(old) = flag {
            if !value.is_finite() || (*old - value).abs() > 0.05 {
                return None;
            }
            *flag = Level::ObservedDb(value);
        }
        Some(())
    };
    update(&mut qualified.total_db, fitted.db)?;
    for (i, c) in qualified.components.iter_mut().enumerate() {
        update(&mut c.relative_db, *fitted.component_db.get(i)?)?;
    }
    Some(qualified)
}

pub fn analyze_three(posts: [&[f64]; 3], fs: f64, recipe: ImdRecipe, limit: f64) -> ImdTemporal {
    analyze_three_with_range(posts, fs, recipe, limit).0
}
pub fn analyze_three_with_range(
    posts: [&[f64]; 3],
    fs: f64,
    recipe: ImdRecipe,
    limit: f64,
) -> (ImdTemporal, Option<[f64; 2]>) {
    let (base, freq, smpte) = match recipe {
        ImdRecipe::Smpte => (
            20.,
            vec![
                60., 7000., 6700., 6760., 6820., 6880., 6940., 7060., 7120., 7180., 7240., 7300.,
            ],
            true,
        ),
        ImdRecipe::Difference => (1000., vec![19000., 20000., 1000., 18000., 21000.], false),
    };
    let frames = posts[0].len();
    if !fs.is_finite()
        || fs <= 0.
        || !limit.is_finite()
        || limit <= 0.
        || posts.iter().any(|v| v.len() != frames)
    {
        return (ImdTemporal::Insufficient, None);
    }
    let Some(w) = super::harmonic_temporal::temporal_window_samples(frames, fs, base) else {
        return (ImdTemporal::TooShort, None);
    };
    let tail = super::harmonic_temporal::temporal_tail_samples(fs);
    let end = frames - tail;
    let count = super::harmonic_temporal::temporal_window_count(frames, fs, w).unwrap_or(0);
    if count < 3 {
        return (ImdTemporal::TooShort, None);
    }

    // Independent captures with exactly the same returned samples cannot
    // make deterministic quantisation or unmodelled lines stochastic noise.
    let repeated_exact = posts[1] == posts[0] && posts[2] == posts[0];
    let mut votes = true;
    let r4_scope = smpte && (3 * w) as f64 * 20. == fs * 9.;
    let mut short_votes = !r4_scope;
    let mut r4_moves = 0_usize;
    let mut moved = false;
    let mut aggregate: [Vec<f64>; 3] = std::array::from_fn(|_| Vec::with_capacity(count));
    let mut sigmas: [Vec<f64>; 3] = std::array::from_fn(|_| Vec::with_capacity(count));
    let mut range = [f64::INFINITY, f64::NEG_INFINITY];
    for (index, post) in posts.into_iter().enumerate() {
        let start = end - count * w;
        let mut values = Vec::with_capacity(count);
        for j in 0..count {
            let b = start + j * w;
            let Some(mut r) = fit(&post[b..b + w], fs, &freq, smpte) else {
                return (ImdTemporal::Insufficient, None);
            };
            if repeated_exact {
                r.sigma = 0.;
            }
            values.push(r);
        }
        let low = values.iter().map(|x| x.db).fold(f64::INFINITY, f64::min);
        let high = values
            .iter()
            .map(|x| x.db)
            .fold(f64::NEG_INFINITY, f64::max);
        let sigma = values.iter().map(|x| x.sigma).fold(0., f64::max);
        range[0] = range[0].min(low);
        range[1] = range[1].max(high);
        moved |= high - low > limit + 6.4 * sigma;
        votes &= values
            .windows(2)
            .any(|p| (p[1].db - p[0].db).abs() > limit.max(3. * p[1].sigma.hypot(p[0].sigma)));
        if r4_scope {
            use super::imd_smpte_motion::{classify, Witness};
            if let Witness::Moved { low, high } = classify(&post[end - 3 * w..end], fs, limit) {
                r4_moves += 1;
                range[0] = range[0].min(low);
                range[1] = range[1].max(high);
            }
        } else {
            let Some(short) = short_motion(&post[end - 3 * w..end], fs, &freq, smpte, base, limit)
            else {
                return (ImdTemporal::Insufficient, None);
            };
            short_votes &= short.voted;
            moved |= short.moved;
            if short.voted || short.moved {
                range[0] = range[0].min(short.low);
                range[1] = range[1].max(short.high);
            }
        }
        aggregate[index] = values.iter().map(|q| q.db).collect();
        sigmas[index] = values.iter().map(|q| q.sigma).collect();
    }
    use super::distortion_settlement::{series, Nine};
    let verdict = if r4_moves == 3 {
        ImdTemporal::Moved
    } else if r4_moves != 0 {
        // An isolated take cannot establish motion across the three trials.
        ImdTemporal::Unsettled
    } else if votes || short_votes {
        ImdTemporal::Varying
    } else if moved {
        ImdTemporal::Moved
    } else {
        match series(
            aggregate.each_ref().map(|x| x.as_slice()),
            sigmas.each_ref().map(|x| x.as_slice()),
            w as f64 / fs,
        ) {
            Nine::Single { .. } => ImdTemporal::SingleAllowed,
            Nine::RepeatRange { low, high } => {
                range = [low, high];
                ImdTemporal::Varying
            }
            Nine::NoiseRange { low, high } => {
                range = [low, high];
                ImdTemporal::NoiseRange
            }
            Nine::NotMeasured => ImdTemporal::Insufficient,
            Nine::NotSettled => ImdTemporal::Unsettled,
        }
    };
    (verdict, Some(range))
}

#[cfg(test)]
#[path = "imd_temporal_tests.rs"]
mod tests;
