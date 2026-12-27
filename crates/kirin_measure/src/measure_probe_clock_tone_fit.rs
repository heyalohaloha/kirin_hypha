//! Variable projection for the independent within-take clock observation.
//! This is a measurement proof candidate, not a DAW timing correction.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct ToneFit {
    pub frequency_hz: f64,
    pub amplitude: f64,
    pub residual_rms: f64,
    pub frequency_sigma_hz: f64,
    pub amplitude_uncertainty_db: f64,
}
fn at(input: &[f32], fs: f64, hz: f64) -> Option<(f64, f64)> {
    if input.len() < 4 || !hz.is_finite() || hz <= 0. || hz >= fs * 0.5 {
        return None;
    }
    let mut gram = [[0.; 3]; 3];
    let mut rhs = [0.; 3];
    let mut yy = 0.;
    let angle = std::f64::consts::TAU * hz / fs;
    for (i, &v) in input.iter().enumerate() {
        let v = f64::from(v);
        if !v.is_finite() {
            return None;
        }
        let (s, c) = (angle * i as f64).sin_cos();
        let z = [1., s, c];
        yy += v * v;
        for j in 0..3 {
            rhs[j] += z[j] * v;
            for k in 0..=j {
                gram[j][k] += z[j] * z[k];
            }
        }
    }
    // Mirror the lower triangle.
    (gram[0][1], gram[0][2], gram[1][2]) = (gram[1][0], gram[2][0], gram[2][1]);
    let mut l = [[0.; 3]; 3];
    for j in 0..3 {
        for k in 0..=j {
            let a = gram[j][k] - (0..k).map(|i| l[j][i] * l[k][i]).sum::<f64>();
            if j == k {
                if a <= 1e-8 * input.len() as f64 || !a.is_finite() {
                    return None;
                }
                l[j][k] = a.sqrt();
            } else {
                l[j][k] = a / l[k][k];
            }
        }
    }
    let mut b = rhs;
    for j in 0..3 {
        b[j] = (b[j] - (0..j).map(|k| l[j][k] * b[k]).sum::<f64>()) / l[j][j];
    }
    for j in (0..3).rev() {
        b[j] = (b[j] - ((j + 1)..3).map(|k| l[k][j] * b[k]).sum::<f64>()) / l[j][j];
    }
    let amplitude = b[1].hypot(b[2]);
    let residual = (yy - b.iter().zip(rhs).map(|(&x, y)| x * y).sum::<f64>()).max(0.);
    (amplitude.is_finite() && amplitude > 1e-15 && residual.is_finite())
        .then_some((amplitude, residual))
}
/// Frequency and magnitude in one already sealed observed tone. No correction
/// is licensed merely by finding a best fit; caller compares its own result.
pub fn within_take_tone_fit(input: &[f32], rate: u32, nominal: f64) -> Option<ToneFit> {
    let fs = f64::from(rate);
    if !nominal.is_finite()
        || nominal < 20.
        || nominal >= fs * 0.49
        || input.len() < ((fs * 0.15).ceil() as usize)
    {
        return None;
    }
    // An exact mains-frequency component has no unique meaning without the
    // independently measured quiet return; no drift estimate is asserted.
    if [50., 60.]
        .into_iter()
        .any(|hum| (nominal - hum).abs() < 1e-9)
    {
        return None;
    }
    let mut lo = nominal * (1. - 100e-6);
    let mut hi = nominal * (1. + 100e-6);
    let golden = 0.6180339887498949;
    let mut a = hi - (hi - lo) * golden;
    let mut b = lo + (hi - lo) * golden;
    let mut va = at(input, fs, a)?.1;
    let mut vb = at(input, fs, b)?.1;
    for _ in 0..36 {
        if va < vb {
            hi = b;
            b = a;
            vb = va;
            a = hi - (hi - lo) * golden;
            va = at(input, fs, a)?.1;
        } else {
            lo = a;
            a = b;
            va = vb;
            b = lo + (hi - lo) * golden;
            vb = at(input, fs, b)?.1;
        }
    }
    let frequency_hz = (lo + hi) * 0.5;
    if (frequency_hz / nominal - 1.).abs() >= 99e-6 {
        return None;
    }
    let (amplitude, residual) = at(input, fs, frequency_hz)?;
    // Local curvature is a proof of sensitivity, not a promise that a
    // nonlinear or unmodelled return is white noise. Report it explicitly.
    let step = (nominal * 1e-6).max(1e-6);
    let (al, sl) = at(input, fs, frequency_hz - step)?;
    let (ah, sh) = at(input, fs, frequency_hz + step)?;
    let curvature = (sl + sh - 2. * residual) / (step * step);
    if !curvature.is_finite() || curvature <= 0. {
        return None;
    }
    let variance = residual / (input.len() - 3) as f64;
    let frequency_sigma_hz = (2. * variance / curvature).sqrt();
    let gain_step = (20. * (ah / al).log10()).abs() * 0.5;
    let amplitude_uncertainty_db = 3.
        * (gain_step * frequency_sigma_hz / step).hypot(
            20. / 10_f64.ln() * (2. / input.len() as f64).sqrt() * variance.sqrt() / amplitude,
        );
    if !frequency_sigma_hz.is_finite() || !amplitude_uncertainty_db.is_finite() {
        return None;
    }
    Some(ToneFit {
        frequency_hz,
        amplitude,
        residual_rms: (residual / input.len() as f64).sqrt(),
        frequency_sigma_hz,
        amplitude_uncertainty_db,
    })
}
