//! Settled harmonic value candidate: identical joint sinusoidal fit on
//! coherent and noncoherent finite windows. Never changes source receipt.
use super::{
    distortion::{resolution, verdict, Line, Sum, CAPTURE_RATIO},
    harmonic_temporal::{
        fit_details, fit_with_orders, temporal_tail_samples, temporal_window_count,
        temporal_window_samples,
    },
    harmonics::{Harmonic, Harmonics, Level},
};
use rustfft::{num_complex::Complex, FftPlanner};

fn residual(input: &[f64], coeff: &[f64], fs: f64, hz: f64) -> Option<Vec<f64>> {
    if (coeff.len() - 1) / 2 > 128 {
        let model = super::harmonic_ls_operator::synthesize(
            coeff,
            input.len(),
            std::f64::consts::TAU * hz / fs,
        )?;
        return Some(input.iter().zip(model).map(|(&x, y)| x - y).collect());
    }
    Some(
        input
            .iter()
            .enumerate()
            .map(|(i, &v)| {
                let (s, c) = (std::f64::consts::TAU * hz * i as f64 / fs).sin_cos();
                let (mut sh, mut ch) = (s, c);
                let mut predicted = coeff[0];
                for a in coeff[1..].as_chunks::<2>().0 {
                    predicted += a[0] * sh + a[1] * ch;
                    (sh, ch) = (sh * c + ch * s, ch * c - sh * s);
                }
                v - predicted
            })
            .collect(),
    )
}
fn spectrum(input: &[f64]) -> Vec<f64> {
    let n = input.len();
    let mut v = input
        .iter()
        .map(|&x| Complex::new(x, 0.))
        .collect::<Vec<_>>();
    FftPlanner::<f64>::new().plan_fft_forward(n).process(&mut v);
    v[..=n / 2]
        .iter()
        .enumerate()
        .map(|(i, x)| {
            let factor = if i == 0 || 2 * i == n { 1. } else { 2. };
            (factor * (x.norm() / n as f64).powi(2)).sqrt()
        })
        .collect()
}
fn amp(c: &[f64], k: usize) -> f64 {
    c[2 * k - 1].hypot(c[2 * k]) * std::f64::consts::FRAC_1_SQRT_2
}
/// Admitted must be the exact full original capture, already checked for
/// source shape and stimulus identity. Full-take numbers are not reused.
pub fn last_window(
    pre: &[f64],
    post: &[f64],
    quiet: Option<&[f64]>,
    fs: f64,
    admitted: &Harmonics,
    extra_floor: Option<(f64, f64)>,
) -> Option<Harmonics> {
    let w = temporal_window_samples(post.len(), fs, admitted.fundamental_hz)?;
    let count = temporal_window_count(post.len(), fs, w)?;
    window_at(
        pre,
        post,
        quiet,
        fs,
        admitted,
        extra_floor,
        count.checked_sub(1)?,
        0,
    )
}
// The arguments are the independent inputs of one window read.
#[allow(clippy::too_many_arguments)]
pub fn window_at(
    pre: &[f64],
    post: &[f64],
    quiet: Option<&[f64]>,
    fs: f64,
    admitted: &Harmonics,
    extra_floor: Option<(f64, f64)>,
    slot: usize,
    orders: usize,
) -> Option<Harmonics> {
    if pre.len() != post.len() || quiet.is_some_and(|q| q.len() != post.len()) {
        return None;
    }
    let hz = admitted.fundamental_hz;
    let w = temporal_window_samples(post.len(), fs, hz)?;
    let tail = temporal_tail_samples(fs);
    let count = temporal_window_count(post.len(), fs, w)?;
    if slot >= count {
        return None;
    }
    let end = post.len() - tail - (count - 1 - slot) * w;
    let start = end - w;
    let pre = &pre[start..end];
    let post = &post[start..end];
    let (_, a) = fit_details(pre, fs, hz)?;
    let (local_stats, b, harmonic_sigma_db) = fit_with_orders(post, fs, hz, orders)?;
    if a.len() != b.len() {
        return None;
    }
    let order = (a.len() - 1) / 2;
    let carrier = amp(&b, 1);
    let source = amp(&a, 1);
    if carrier <= 1e-15 || source <= 1e-15 {
        return None;
    }
    let ar = spectrum(&residual(pre, &a, fs, hz)?);
    let residual_signal = residual(post, &b, fs, hz)?;
    let br = spectrum(&residual_signal);
    let floor = quiet.map(|q| spectrum(&q[start..end]));
    let bin_hz = fs / w as f64;
    let low = (20. / bin_hz).ceil() as usize;
    let high = ((20_000. / bin_hz).floor() as usize).min(w / 2);
    if low > high {
        return None;
    }
    let bin = |f: f64| ((f / bin_hz).round() as usize).min(w / 2);
    let power = |v: &[f64]| v[low..=high].iter().map(|x| x * x).sum::<f64>();
    let noise_floor = extra_floor.map_or(0., |(_, r)| r);
    let line_floor = extra_floor.map_or(0., |(r, _)| r);
    if !noise_floor.is_finite() || !line_floor.is_finite() || noise_floor < 0. || line_floor < 0. {
        return None;
    }
    let quiet_at = |at: usize| {
        floor.as_ref().map_or(0., |v| {
            let start = at.saturating_sub(1);
            let end = (at + 1).min(v.len() - 1);
            v[start..=end].iter().copied().fold(0., f64::max)
        })
    };
    // Preserve the original 20 dB qualification of the returned carrier.
    if carrier <= 10. * line_floor.max(quiet_at(bin(hz))) {
        return None;
    }
    let mut harmonics = Vec::new();
    let mut lines = Vec::new();
    let mut sent_res = power(&ar);
    let mut returned_res = power(&br);
    for k in 2..=order {
        let f = k as f64 * hz;
        let at = bin(f);
        let returned = amp(&b, k);
        let sent = amp(&a, k);
        // Residual has the fitted carriers/orders removed. The existing
        // noise/spill/hum rule is applied to that residual rather than
        // falsely treating finite-window carrier leakage as distortion.
        let local = resolution(&br, bin_hz, at, &[]);
        let quiet_amp = 10. * quiet_at(at).max(line_floor);
        let line = Line {
            returned: returned / carrier,
            sent: sent / source,
            floor: CAPTURE_RATIO.max(local.max(quiet_amp) / carrier),
        };
        harmonics.push(Harmonic {
            order: k,
            hz: f,
            post_dbc: verdict(&[line], Sum::Power).level,
        });
        if (20. ..=20_000.).contains(&f) {
            sent_res += sent * sent;
            returned_res += returned * returned;
            lines.push(line);
        }
    }
    let total_power = carrier * carrier + returned_res;
    let quiet_power = floor
        .as_ref()
        .map_or(0., |v| power(v))
        .max(noise_floor * noise_floor);
    // Separate the band residual from fitted deterministic harmonic lines.
    // Variance of residual powers uses the squared powers themselves; the
    // fitted harmonic/relative-carrier variance comes from their LS covariance.
    let residual_power = power(&br);
    let harmonic_power = (returned_res - residual_power).max(0.);
    let ratio = returned_res / (carrier * carrier);
    let thdn_sigma_db = if returned_res > 0. {
        let noise_var = br[low..=high].iter().map(|v| v.powi(4)).sum::<f64>() / (carrier.powi(4));
        let ln = 10_f64.ln();
        let harmonic_sigma = harmonic_power / (carrier * carrier) * ln / 10.
            * local_stats.sigma_thd_db.unwrap_or(0.);
        let noise_carrier_sigma =
            residual_power / (carrier * carrier) * ln / 10. * local_stats.sigma_fundamental_db;
        let ratio_sigma = (noise_var + harmonic_sigma.powi(2) + noise_carrier_sigma.powi(2)).sqrt();
        let sigma = (10. / ln) * ratio_sigma / (ratio * (1. + ratio));
        sigma.is_finite().then_some(sigma)
    } else {
        None
    };
    let thdn = verdict(
        &[Line {
            returned: (returned_res / total_power).sqrt(),
            sent: (sent_res / (source * source + sent_res)).sqrt(),
            floor: CAPTURE_RATIO.max(10. * (quiet_power / total_power).sqrt()),
        }],
        Sum::Power,
    );
    let thd = (!lines.is_empty()).then(|| verdict(&lines, Sum::Power));
    Some(Harmonics {
        fundamental_hz: hz,
        pre_fundamental_dbfs: 20. * source.log10(),
        post_fundamental_dbfs: 20. * carrier.log10(),
        harmonics,
        thd_db: thd.map_or(Level::OutOfRange, |v| v.level),
        thdn_db: thdn.level,
        noise_floor_dbfs: admitted.noise_floor_dbfs,
        thd_limit_db: thd.and_then(|v| v.limit_db),
        thdn_limit_db: thdn.limit_db,
        band_low_hz: 20.,
        band_high_hz: 20_000.,
        temporal: None,
        temporal_failure: 0,
        thdn_sigma_db,
        thdn_windows: None,
        harmonic_sigma_db,
        harmonic_windows: Vec::new(),
    })
}
