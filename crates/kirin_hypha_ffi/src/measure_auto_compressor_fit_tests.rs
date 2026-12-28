use super::*;
fn key(x: f64, t: f64, knee: f64, ratio: f64) -> f64 {
    let d = x - t;
    let h = if d <= -knee / 2. {
        0.
    } else if d >= knee / 2. {
        d
    } else {
        (d + knee / 2.).powi(2) / (2. * knee)
    };
    1.5 + (1. / ratio - 1.) * h
}
fn curve(f: impl Fn(f64) -> f64, quick: bool) -> Vec<(f64, f64)> {
    let (lo, step) = if quick { (-42, 6) } else { (-36, 3) };
    (lo..=0)
        .step_by(step)
        .map(|i| (f64::from(i), f(f64::from(i))))
        .collect()
}
#[test]
fn six_transfers_and_grid_spacing_do_not_overstate_compressor_values() {
    let fit_at = |t, k, r| fit(&curve(|x| key(x, t, k, r), false), 3.);
    let close = |a: Option<f64>, b: f64, tol: f64| assert!((a.unwrap() - b).abs() <= tol);
    let hard = fit_at(-18., 0., 4.);
    close(hard.threshold, -18., 0.25);
    close(hard.ratio, 4., 0.4);
    assert!(hard.knee.is_none());
    let soft_on_grid = fit_at(-18., 6., 4.);
    close(soft_on_grid.threshold, -18., 0.25);
    close(soft_on_grid.ratio, 4., 0.4);
    assert!(soft_on_grid.knee.is_none());
    let soft = fit_at(-17.5, 6., 4.);
    close(soft.threshold, -17.5, 0.5);
    close(soft.ratio, 4., 0.4);
    let broad = fit_at(-16.5, 10., 4.);
    close(broad.knee, 10., 2.);
    let quick = fit(&curve(|x| key(x, -18., 6., 4.), true), 6.);
    assert!(quick.knee.is_none());
    let limiter = fit_at(-18., 0., 10.);
    close(limiter.ratio, 10., 0.8);
    for bad in [
        curve(|_| 0., false),
        curve(|x| (x + 18.).max(0.) * 0.4, false),
        curve(
            |x| {
                let a = 10_f64.powf(x / 20.);
                20. * ((a * 8.).tanh() / (a * 8.)).log10()
            },
            false,
        ),
    ] {
        assert!(fit(&bad, 3.).ratio.is_none());
    }
}
#[test]
fn envelope_resolves_only_adequately_sampled_one_stage_and_rejects_two_stage() {
    let (rate, aperture) = (8000, 0.010);
    let synth = |attack: f64, release: f64| {
        (0..16000)
            .map(|i| {
                let s = f64::from(i) / f64::from(rate);
                (1. - 0.5 * (0.5 * (-s / attack).exp() + 0.5 * (-s / release).exp())) as f32
            })
            .collect::<Vec<_>>()
    };
    for attack in [0.001, 0.010, 0.050] {
        for release in [0.050, 0.100, 0.200, 0.800] {
            assert_eq!(
                compatible_shape(&synth(attack, attack), 0.5, 1., attack, rate, aperture),
                attack >= 0.040
            );
            assert_eq!(
                compatible_shape(&synth(release, release), 0.5, 1., release, rate, aperture),
                release <= 0.400
            );
        }
    }
    let two = synth(0.050, 0.50);
    let crossing = two.iter().position(|&x| x >= 0.815).unwrap() as f64 / f64::from(rate);
    assert!(!compatible_shape(&two, 0.5, 1., crossing, rate, aperture));
}

#[test]
fn detector_conventions_do_not_imply_the_device_threshold() {
    let midpoint = 10. * 2_f64.log10();
    for (quick, step) in [(true, 6.), (false, 3.)] {
        let peak = fit(&curve(|x| key(x, -18., 0., 4.), quick), step);
        let rms = fit(&curve(|x| key(x - midpoint, -18., 0., 4.), quick), step);
        let feedback = fit(
            &curve(
                |x| {
                    if x <= -18. {
                        0.
                    } else {
                        (x - 54.) / 4. - x
                    }
                },
                quick,
            ),
            step,
        );
        assert_eq!(peak.threshold, Some(-18.));
        assert_eq!(rms.threshold, Some(-15.));
        assert_eq!(feedback.threshold, peak.threshold);
        assert!((rms.ratio.unwrap() - 4.).abs() <= 0.4);
    }
}

#[test]
fn parallel_mix_does_not_claim_the_wet_detector_settings() {
    for (quick, step) in [(true, 6.), (false, 3.)] {
        let mixed = curve(
            |x| {
                let effect_db = key(x, -18., 0., 4.) - 1.5;
                20. * (0.5 + 0.5 * 10_f64.powf(effect_db / 20.)).log10()
            },
            quick,
        );
        assert!(fit(&mixed, step).ratio.is_none());
    }
}

/// Near a limiter, ratios a quarter apart differ by less than the allowed
/// residual once the makeup gain is free: no number is better than one of them.
#[test]
fn a_ratio_that_the_residual_cannot_pin_down_is_not_reported() {
    for (threshold, ratio) in [(-12., 40.), (-12., 50.), (-6., 20.)] {
        let points = curve(|x| key(x, threshold, 0., ratio), false);
        assert!(fit(&points, 3.).ratio.is_none(), "{threshold} {ratio}");
    }
    for (threshold, ratio) in [(-18., 10.), (-24., 20.), (-18., 2.)] {
        let found = fit(&curve(|x| key(x, threshold, 0., ratio), false), 3.).ratio;
        assert!(
            (found.unwrap() / ratio - 1.).abs() <= 0.1,
            "{ratio} {found:?}"
        );
    }
}

#[test]
fn a_feasible_makeup_and_ratio_survive_even_when_the_least_squares_shape_does_not() {
    let points = [
        (-42., 0.),
        (-36., 0.),
        (-30., 0.),
        (-24., 0.),
        (-18., 0.),
        (-12., -0.013672),
        (-6., -2.310547),
        (0., -7.437500),
    ];
    let alternate = |x| -0.06 + (1. / 8. - 1.) * hinge(x, -8.5, 0.);
    assert!(points
        .iter()
        .all(|&(x, gain)| (gain - alternate(x)).abs() < 0.0642244));
    assert!(fit(&points, 6.).ratio.is_none());
}

#[test]
fn a_feasible_alternate_just_over_ten_percent_is_not_a_ratio_reading() {
    let ambiguous = curve(|x| key(x, -18., 0., 21.), true);
    assert!(fit(&ambiguous, 6.).ratio.is_none());
    let resolved = curve(|x| key(x, -18., 0., 4.), true);
    assert!((fit(&resolved, 6.).ratio.unwrap() - 4.).abs() < 0.001);
}
