use kirin_measure::measure_noise_stationarity::{
    four_windows_stationary, quiet_stationarity_limit_db, window_sigma_db,
};
#[test]
fn bandwidth_matters_without_inventing_a_measurement() {
    let lim = quiet_stationarity_limit_db(1000., 0.1).unwrap();
    assert!((2.95..2.97).contains(&lim));
    let x = [1., 1.1, 1.2, 1.4];
    assert!(10. * 1.4_f64.log10() > 1.);
    assert_eq!(four_windows_stationary(x, 1000., 0.1), Some(true));
    assert_eq!(
        four_windows_stationary([1., 1., 1., 2.], 1000., 0.1),
        Some(false)
    );
    assert_eq!(quiet_stationarity_limit_db(20_000., 0.1), Some(1.));
    for b in [0., -1., f64::NAN, f64::INFINITY, 1.] {
        assert_eq!(window_sigma_db(b, 0.1), None);
    }
    assert_eq!(four_windows_stationary([0.; 4], 1000., 0.1), None);
    assert_eq!(
        four_windows_stationary([1., 1., 1., f64::NAN], 1000., 0.1),
        None
    );
}

#[test]
fn effective_sample_count_matches_direct_signed_autocorrelation() {
    use kirin_measure::measure_noise_stationarity::effective_samples;
    for n in [32, 63, 128, 255] {
        let x: Vec<_> = (0..n)
            .map(|i| (i as f64 * 0.37).sin() + 0.2 * (i as f64 * 1.9).cos())
            .collect();
        let mean = x.iter().sum::<f64>() / n as f64;
        let x: Vec<_> = x.into_iter().map(|v| v - mean).collect();
        let r0 = x.iter().map(|v| v * v).sum::<f64>();
        let sum = 1.
            + 2. * (1..n)
                .map(|k| {
                    let r = x[..n - k]
                        .iter()
                        .zip(&x[k..])
                        .map(|(a, b)| a * b)
                        .sum::<f64>();
                    (r / r0).powi(2)
                })
                .sum::<f64>();
        let want = n as f64 / sum;
        assert!((effective_samples(&x).unwrap() - want).abs() < 1e-9);
    }
    assert_eq!(effective_samples(&[0.1; 128]), None);
    assert_eq!(effective_samples(&[f64::NAN; 128]), None);
}

#[test]
fn resolved_mains_line_is_not_allowed_to_hide_gain_change() {
    use kirin_measure::measure_noise_stationarity::{mains_and_noise_stationarity, Stationarity};
    for rate in [44100, 48000, 88200, 96000, 176400, 192000] {
        let n = rate as usize / 10;
        let capture = |gain_db: f64| {
            std::array::from_fn::<_, 4, _>(|j| {
                let a = 10_f64.powf(gain_db * j as f64 / 3. / 20.) * 1e-7;
                (0..n)
                    .map(|i| {
                        let t = (j * n + i) as f64 / f64::from(rate);
                        a * ((std::f64::consts::TAU * 50. * t).sin()
                            + 0.3 * (std::f64::consts::TAU * 977. * t + 0.2).sin())
                    })
                    .collect::<Vec<_>>()
            })
        };
        let fixed = capture(0.);
        assert_eq!(
            mains_and_noise_stationarity(fixed.each_ref().map(|x| x.as_slice()), rate),
            Stationarity::Stable
        );
        for gain in [3., 6., 12.] {
            let y = capture(gain);
            assert_eq!(
                mains_and_noise_stationarity(y.each_ref().map(|x| x.as_slice()), rate),
                Stationarity::Moved,
                "{rate} {gain}"
            );
        }
    }
}
