use super::*;
fn fixed_probe() -> Vec<f32> {
    use crate::measure_probe_signal::{Probe, ProbePlan};
    ProbePlan {
        rate_hz: 48000,
        seed: 18101,
        sync_peak_dbfs: None,
        probe: Probe::Pink {
            frames: 192000,
            peak_dbfs: -18.,
        },
    }
    .build_offline()
    .unwrap()
    .samples()
    .to_vec()
}
fn lpm_observation(x: &[f32], y: &[f32], hz: f64) -> Option<lpm::LpmPoint> {
    lpm::point(
        &lpm::spectrum(x)?,
        &lpm::spectrum(y)?,
        hz,
        lpm::tail40(x, y, 48000)?,
    )
}
#[test]
fn nonlinear_tanh_has_a_local_gain_reading() {
    let x = fixed_probe();
    let y = x.iter().map(|v| (2. * v).tanh() / 2.).collect::<Vec<_>>();
    assert!(lpm_observation(&x, &y, 1000.).is_some());
}
#[test]
fn narrow_delay_is_not_a_scalar_at_low_resolution() {
    let x = fixed_probe();
    let d = 15984;
    let y = x
        .iter()
        .enumerate()
        .map(|(i, v)| 0.9 * v + 0.1 * if i >= d { x[i - d] } else { 0. })
        .collect::<Vec<_>>();
    assert!(lpm_observation(&x, &y, 31.5).is_none());
}
#[test]
fn long_decay_is_not_a_scalar_at_low_resolution() {
    let x = fixed_probe();
    let n = x.len();
    let fft_n = (n + 144000).next_power_of_two();
    let mut a = vec![Complex::<f64>::default(); fft_n];
    let mut h = a.clone();
    let mut state = 0x31_u64;
    for (i, &v) in x.iter().enumerate() {
        a[i].re = f64::from(v);
    }
    for (i, v) in h[..144000].iter_mut().enumerate() {
        state = state.wrapping_mul(6364136223846793005).wrapping_add(1);
        v.re =
            ((state >> 32) as f64 / u32::MAX as f64 * 2. - 1.) * (-6.91 * i as f64 / 144000.).exp();
    }
    let norm = h.iter().map(|z| z.norm_sqr()).sum::<f64>().sqrt();
    for v in &mut h {
        *v *= 0.25 / norm;
    }
    h[0].re += 1.;
    let mut planner = FftPlanner::new();
    let fft = planner.plan_fft_forward(fft_n);
    fft.process(&mut a);
    fft.process(&mut h);
    for (v, h) in a.iter_mut().zip(h) {
        *v *= h;
    }
    planner.plan_fft_inverse(fft_n).process(&mut a);
    let y = a[..n]
        .iter()
        .map(|v| (v.re / fft_n as f64) as f32)
        .collect::<Vec<_>>();
    assert!(lpm_observation(&x, &y, 31.5).is_none());
}
#[test]
fn q12_response_keeps_a_correct_observed_point() {
    let x = fixed_probe();
    let fs = 48000.;
    let f = 40.;
    let q = 12.;
    let a = 10_f64.powf(12. / 40.);
    let omega = TAU * f / fs;
    let alpha = omega.sin() / (2. * q);
    let c = omega.cos();
    let b = [1. + alpha * a, -2. * c, 1. - alpha * a];
    let d = [1. + alpha / a, -2. * c, 1. - alpha / a];
    let mut output = vec![0_f64; x.len()];
    for i in 0..x.len() {
        let mut y = b[0] * f64::from(x[i]);
        for j in 1..=2 {
            if i >= j {
                y += b[j] * f64::from(x[i - j]) - d[j] * output[i - j];
            }
        }
        output[i] = y / d[0];
    }
    let y = output.into_iter().map(|v| v as f32).collect::<Vec<_>>();
    let hz = 50.;
    let z = Complex::from_polar(1., -TAU * hz / fs);
    let truth = (b[0] + b[1] * z + b[2] * z * z) / (d[0] + d[1] * z + d[2] * z * z);
    let observed = lpm_observation(&x, &y, hz).expect("supported Q12 response");
    assert!((20. * (observed.h.norm() / truth.norm()).log10()).abs() <= 0.1);
}

#[test]
fn unresolved_q12_at_exact_center_is_not_an_incorrect_scalar() {
    let x = fixed_probe();
    let fs = 48000.;
    let f = 63.;
    let omega = TAU * f / fs;
    let alpha = omega.sin() / 24.;
    let c = omega.cos();
    for db in [12_f64, -12.] {
        let a = 10_f64.powf(db / 40.);
        let b = [1. + alpha * a, -2. * c, 1. - alpha * a];
        let d = [1. + alpha / a, -2. * c, 1. - alpha / a];
        let mut out = vec![0_f64; x.len()];
        for i in 0..x.len() {
            let mut y = b[0] * f64::from(x[i]);
            for j in 1..=2 {
                if i >= j {
                    y += b[j] * f64::from(x[i - j]) - d[j] * out[i - j];
                }
            }
            out[i] = y / d[0];
        }
        let y = out.into_iter().map(|v| v as f32).collect::<Vec<_>>();
        if let Some(p) = lpm_observation(&x, &y, f) {
            assert!((20. * p.h.norm().log10() - db).abs() <= 0.1);
        }
    }
}
