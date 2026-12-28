use kirin_measure::{
    measure_offline::{
        harmonics::{analyze_coherent_tone, Level},
        intermodulation::{analyze_imd, ImdRecipe},
        stereo::{measure_stereo_point, Basis, Capture},
        time_response::impulse_response,
    },
    measure_probe_delay::estimate_pilot_delay,
    measure_probe_response::{deconvolve_response, PhaseBasis},
};

const RATES: [u32; 3] = [44_100, 48_000, 96_000];

fn tone(n: usize, bin: usize, amplitude: f64, phase: f64) -> Vec<f64> {
    (0..n)
        .map(|i| {
            amplitude * (std::f64::consts::TAU * i as f64 * bin as f64 / n as f64 + phase).sin()
        })
        .collect()
}

fn near(x: f64, expected: f64, tolerance: f64) {
    assert!(
        x.is_finite() && (x - expected).abs() <= tolerance,
        "actual={x} expected={expected} tolerance={tolerance}"
    );
}

fn db(x: Level) -> f64 {
    match x {
        Level::ObservedDb(value) => value,
        others => panic!("expected measured dB, got {others:?}"),
    }
}

#[test]
fn known_harmonic_noise_and_independent_rms_are_distinct_at_native_rates() {
    for rate in RATES {
        let n = rate as usize / 10;
        let pre = tone(n, 100, 0.5, 0.0);
        let h2 = tone(n, 200, 0.1, 0.0);
        let unrelated = tone(n, 187, 0.05, 0.0);
        let quiet = tone(n, 150, 0.0001, 0.0);
        let post: Vec<_> = (0..n).map(|j| pre[j] + h2[j] + unrelated[j]).collect();

        // Exact RMS squares: 0.125 carrier, 0.005 harmonic, 0.00125 residual tone.
        // The two denominators intentionally differ; they are not a certified filter.
        let x = analyze_coherent_tone(&pre, &post, Some(&quiet), f64::from(rate), 100).unwrap();
        near(x.fundamental_hz, 1000.0, 1e-9);
        near(db(x.thd_db), 10.0 * (0.005_f64 / 0.125).log10(), 0.01);
        near(db(x.thdn_db), 10.0 * (0.00625_f64 / 0.13125).log10(), 0.01);
        near(
            db(x.noise_floor_dbfs.unwrap()),
            10.0 * 5e-9_f64.log10(),
            0.01,
        );
        assert!(
            analyze_coherent_tone(&pre, &post, None, f64::from(rate), 100)
                .unwrap()
                .noise_floor_dbfs
                .is_none()
        );
        assert_eq!(
            analyze_coherent_tone(&pre, &pre, Some(&quiet), f64::from(rate), 100)
                .unwrap()
                .thdn_db,
            Level::BelowFloor
        );
    }
}

#[test]
fn known_imd_carrier_denominator_is_recipe_specific_at_native_rates() {
    for rate in RATES {
        let n = rate as usize / 10;
        for (recipe, lo, hi, injected_bin, expect_ratio) in [
            (ImdRecipe::Smpte, 6, 700, 694, 0.01_f64 / 0.1),
            (ImdRecipe::Difference, 100, 114, 14, 0.01_f64 / 0.5),
        ] {
            let a = tone(n, lo, 0.4, 0.0);
            let b = tone(n, hi, 0.1, 0.0);
            let spur = tone(n, injected_bin, 0.01, 0.0);
            let pre: Vec<_> = (0..n).map(|j| a[j] + b[j]).collect();
            let post: Vec<_> = (0..n).map(|j| pre[j] + spur[j]).collect();
            let x = analyze_imd(&pre, &post, f64::from(rate), [lo, hi], recipe).unwrap();
            near(db(x.total_db), 20.0 * expect_ratio.log10(), 0.01);
            assert!(x.components.iter().any(|part|
                part.hz == injected_bin as f64 * 10.0 &&
                matches!(part.relative_db, Level::ObservedDb(v) if (v - 20.0 * expect_ratio.log10()).abs() <= 0.01)));
        }
    }
}

#[test]
fn known_gain_raw_phase_group_delay_and_alignment_agree_in_seconds() {
    for rate in RATES {
        let frames = rate as usize / 10;
        let lag = rate as usize / 1000;
        let mut src = vec![0.0; frames];
        src[0] = 1.0;
        let mut post = vec![0.0; frames];
        post[lag] = 0.5;
        let raw = deconvolve_response(&src, &post, rate, PhaseBasis::Raw).unwrap();
        let aligned = deconvolve_response(
            &src,
            &post,
            rate,
            PhaseBasis::Aligned {
                delay_samples: lag as f64,
            },
        )
        .unwrap();
        // 250 Hz avoids a wrapped half-turn. One sample of uncertainty is not
        // substituted for the exact known delay of this synthetic fixture.
        let b = &raw[25];
        let dt = lag as f64 / f64::from(rate);
        near(b.hz, 250.0, 1e-9);
        near(b.gain_db.unwrap(), 20.0 * 0.5_f64.log10(), 0.01);
        near(
            b.phase_radians.unwrap(),
            -std::f64::consts::TAU * 250.0 * dt,
            1e-8,
        );
        near(b.group_delay_seconds.unwrap(), dt, 1e-9);
        near(aligned[25].phase_radians.unwrap(), 0.0, 1e-8);

        // Isolated impulse vs independently generated non-periodic pilot.
        let mut ir = vec![0.0; 1024];
        ir[lag] = 0.5;
        near(
            impulse_response(&ir, f64::from(rate), 32)
                .unwrap()
                .peak_sample,
            lag as f64,
            1e-8,
        );
        let mut state = 3_u32;
        let pilot: Vec<f32> = (0..127)
            .map(|_| {
                state = state.wrapping_mul(1664525).wrapping_add(1013904223);
                ((state >> 8) as f32 / 16_777_216.0 - 0.5) * 0.5
            })
            .collect();
        let max_lag = 256;
        let mut capture = vec![0.0; pilot.len() + max_lag];
        capture[lag..lag + pilot.len()].copy_from_slice(&pilot);
        near(
            estimate_pilot_delay(&pilot, &capture, rate, max_lag)
                .unwrap()
                .lag_samples,
            lag as f64,
            0.1,
        );
    }
}

#[test]
fn stereo_phase_and_direction_are_relative_to_their_own_pre() {
    for rate in RATES {
        let n = rate as usize / 10;
        let pre = tone(n, 100, 0.5, 0.0);
        let l = tone(n, 100, 0.5, 30_f64.to_radians());
        let r = tone(n, 100, 0.25, -20_f64.to_radians());
        let leak = tone(n, 100, 0.005, 0.0);
        let zero = vec![0.0; n];
        let x = measure_stereo_point(
            Basis::LeftRight,
            [
                Capture {
                    pre: &pre,
                    post_left: &l,
                    post_right: &leak,
                },
                Capture {
                    pre: &pre,
                    post_left: &zero,
                    post_right: &r,
                },
            ],
            f64::from(rate),
            100,
        )
        .unwrap();
        near(x.matrix[0][0].phase_deg.unwrap(), 30.0, 0.01);
        near(x.matrix[1][1].phase_deg.unwrap(), -20.0, 0.01);
        near(db(x.leakage_db[0].unwrap()), -40.0, 0.01);
        assert_eq!(x.leakage_db[1], Some(Level::BelowFloor));
        assert!(x.matrix[0][1].phase_deg.is_none());
    }
}
