use kirin_measure::measure_probe_delay::same_take_clock_stable;
use kirin_measure::measure_probe_hardware::response::{
    post_input_clip_warning, post_input_clip_warning_interleaved,
};

#[test]
fn clip_warns_only_for_full_scale_same_signed_three_sample_maximum() {
    let edge = 10.0_f64.powf(-0.01 / 20.);
    let below = f32::from_bits((edge as f32).to_bits() - 1);
    let above = f32::from_bits((edge as f32).to_bits() + 1);
    for rate in [44100, 48000, 88200, 96000, 176400, 192000] {
        let mut pcm = vec![0.; rate / 40];
        for sign in [-1., 1.] {
            for (amp, expected) in [(below, false), (above, true), (0.9, false), (1., true)] {
                pcm[4..7].fill(amp * sign);
                assert_eq!(post_input_clip_warning(&pcm), expected, "{rate} amp {amp}");
                pcm[6] = 0.;
                assert!(!post_input_clip_warning(&pcm));
                pcm[6] = amp * sign;
                pcm[5] = -amp * sign;
                assert!(!post_input_clip_warning(&pcm));
                pcm[4..7].fill(0.);
            }
        }
        pcm[1] = f32::NAN;
        assert!(!post_input_clip_warning(&pcm));
    }
}

#[test]
fn clock_drift_requires_two_finite_nonnegative_same_take_delays() {
    for (f, l, expected) in [
        (0., 0.1, true),
        (0.1, 0., true),
        (0., 0.10000001, false),
        (10000., 10000.09, true),
        (10000., 10000.11, false),
        (f64::NAN, 0., false),
        (0., f64::INFINITY, false),
        (-1., 0., false),
    ] {
        assert_eq!(same_take_clock_stable(f, l), expected);
    }
}

#[test]
fn stereo_warning_requires_three_time_samples_of_one_lane() {
    for rate in [44100, 48000, 88200, 96000, 176400, 192000] {
        let mut x = vec![0.; rate / 20 * 2];
        x[8] = 1.;
        x[9] = 1.;
        x[10] = 1.;
        assert!(!post_input_clip_warning_interleaved(&x, 2));
        x[12] = 1.;
        assert!(post_input_clip_warning_interleaved(&x, 2));
        x[8] = 0.;
        x[10] = 0.;
        x[12] = 0.;
        x[9] = 1.;
        x[11] = 1.;
        x[13] = 1.;
        assert!(post_input_clip_warning_interleaved(&x, 2));
        x.fill(0.);
        let n = 2_f32.sqrt().recip();
        for (i, z) in x.as_chunks_mut::<2>().0.iter_mut().enumerate() {
            z[0] = if i % 4 < 2 { n } else { -n };
        }
        // Inter-sample peak may exceed sample peak. No plateau at 0 dBFS.
        assert!(!post_input_clip_warning_interleaved(&x, 2));
    }
}

#[test]
fn real_clock_coordinates_distinguish_linear_from_changed_path() {
    use kirin_measure::measure_probe_delay::clock_trend::{classify, Trend};
    for rate in [44100_i64, 48000, 88200, 96000, 176400, 192000] {
        let t0 = 9_000_000_000_i64;
        for ppm in [-50., -10., -1., 0., 1., 10., 50.] {
            let a = rate as f64 * 0.05;
            let lag = |t| a + (t - t0) as f64 * ppm * 1e-6;
            let t1 = t0 + rate * 49;
            let t2 = t0 + rate * 300;
            let points = [(t0, lag(t0)), (t1, lag(t1)), (t2, lag(t2))];
            if ppm == 0. {
                assert_eq!(classify(&points), Trend::Stable);
            } else {
                let Trend::Linear {
                    ppm: got,
                    middle_error_samples: e,
                } = classify(&points)
                else {
                    panic!("{rate} {ppm}")
                };
                assert!((got - ppm).abs() < 1e-9 && e < 1e-8);
            }
            let mut step = points;
            step[1].1 += 0.101;
            assert_eq!(classify(&step), Trend::Unstable);
            if ppm != 0. {
                assert_eq!(classify(&[points[0], points[2]]), Trend::Unstable);
            }
        }
        assert_eq!(classify(&[(t0, 20.), (t0 + 1, 20.1)]), Trend::Stable);
        assert_eq!(classify(&[(t0, 20.), (t0 + 1, 20.1001)]), Trend::Unstable);
        assert_eq!(classify(&[(t0, 20.), (t0, 20.)]), Trend::Unstable);
    }
}
#[test]
fn within_take_fit_is_not_proof_for_mains_or_missing_samples() {
    use kirin_measure::measure_probe_delay::clock_trend::tone::within_take_tone_fit;
    for fs in [44100u32, 48000, 88200, 96000, 176400, 192000] {
        for ppm in [-50., 0., 50.] {
            let hz = 1000. * (1. + ppm * 1e-6);
            let x: Vec<f32> = (0..fs)
                .map(|i| {
                    (0.25 * (std::f64::consts::TAU * hz * f64::from(i) / f64::from(fs)).sin())
                        as f32
                })
                .collect();
            let r = within_take_tone_fit(&x, fs, 1000.).unwrap();
            assert!((r.frequency_hz - hz).abs() < 0.001);
            assert!((20. * (r.amplitude / 0.25).log10()).abs() < 0.05);
            assert!(within_take_tone_fit(&x, fs, 50.).is_none());
            let mut bad = x;
            bad[0] = f32::NAN;
            assert!(within_take_tone_fit(&bad, fs, 1000.).is_none());
        }
    }
}
