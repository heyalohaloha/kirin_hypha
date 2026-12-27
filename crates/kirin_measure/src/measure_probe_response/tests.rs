use super::*;

#[test]
fn unity_and_known_delay_are_distinct_for_raw_and_aligned_phase() {
    let mut impulse = vec![0.0; 4800];
    impulse[0] = 1.0;
    let unity = deconvolve_response(&impulse, &impulse, 48_000, PhaseBasis::Raw).unwrap();
    assert!(unity
        .iter()
        .all(|b| b.gain_db.unwrap().abs() < 0.01
            && b.phase_radians.unwrap().abs().to_degrees() < 0.1));
    let mut delay = vec![0.0; impulse.len()];
    delay[64] = 1.0;
    let raw = deconvolve_response(&impulse, &delay, 48_000, PhaseBasis::Raw).unwrap();
    let aligned = deconvolve_response(
        &impulse,
        &delay,
        48_000,
        PhaseBasis::Aligned {
            delay_samples: 64.0,
        },
    )
    .unwrap();
    assert!((raw[100].group_delay_seconds.unwrap() - 64.0 / 48000.0).abs() < 1e-9);
    assert!(aligned[100].phase_radians.unwrap().abs().to_degrees() < 0.1);
}

#[test]
fn calibrated_peaking_biquad_matches_6_db_at_1_khz() {
    let mut input = vec![0.0; 4800];
    input[0] = 1.0;
    let w = TAU * 1000.0 / 48_000.0;
    let a = 10.0f64.powf(6.0 / 40.0);
    let alpha = w.sin() / 2.0; // Q=1
    let a0 = 1.0 + alpha / a;
    let b = [
        (1.0 + alpha * a) / a0,
        -2.0 * w.cos() / a0,
        (1.0 - alpha * a) / a0,
    ];
    let den = [-2.0 * w.cos() / a0, (1.0 - alpha / a) / a0];
    let mut y = vec![0.0f64; input.len()];
    for i in 0..y.len() {
        y[i] = b[0] * f64::from(input[i])
            + i.checked_sub(1)
                .map_or(0.0, |j| b[1] * f64::from(input[j]) - den[0] * y[j])
            + i.checked_sub(2)
                .map_or(0.0, |j| b[2] * f64::from(input[j]) - den[1] * y[j]);
    }
    let output = y.into_iter().map(|v| v as f32).collect::<Vec<_>>();
    let first = deconvolve_response(&input, &output, 48_000, PhaseBasis::Raw).unwrap();
    assert!((first[100].gain_db.unwrap() - 6.0).abs() <= 0.05);
    for _ in 0..2 {
        let next = deconvolve_response(&input, &output, 48_000, PhaseBasis::Raw).unwrap();
        assert!((next[100].gain_db.unwrap() - first[100].gain_db.unwrap()).abs() < 0.01);
    }
}

#[test]
fn fixed_compressor_ratio_preserves_the_expected_static_rms_gain() {
    for input_peak_dbfs in [-30.0_f64, -18.0, -12.0, -6.0] {
        let target = if input_peak_dbfs <= -18.0 {
            input_peak_dbfs
        } else {
            -18.0 + (input_peak_dbfs + 18.0) / 4.0
        };
        let a = 10.0f64.powf(input_peak_dbfs / 20.0);
        let scalar = 10.0f64.powf((target - input_peak_dbfs) / 20.0);
        let pre = (0..4800)
            .map(|i| (a * (TAU * 1000.0 * i as f64 / 48000.0).sin()) as f32)
            .collect::<Vec<_>>();
        let post = pre
            .iter()
            .map(|&p| (f64::from(p) * scalar) as f32)
            .collect::<Vec<_>>();
        assert!(
            (static_gain(&pre, &post).unwrap().gain_db - (target - input_peak_dbfs)).abs() < 0.05
        );
    }
}

#[test]
fn silence_and_unsupported_frequency_bins_are_not_measured_zeroes() {
    let empty = [0.0f32; 64];
    assert_eq!(static_gain(&empty, &empty), Err(ResponseError::NoReference));
    assert_eq!(
        deconvolve_response(&empty, &empty, 48_000, PhaseBasis::Raw),
        Err(ResponseError::NoReference)
    );
    let constant = [0.25f32; 64];
    let response = deconvolve_response(&constant, &constant, 48_000, PhaseBasis::Raw).unwrap();
    assert_eq!(response[0].gain_db, Some(0.0));
    assert_eq!(response[1].gain_db, None);
}

#[test]
fn repeat_summary_keeps_unstable_and_unmeasured_bins_out_of_the_line() {
    let bin = |hz, gain_db| ResponseBin {
        hz,
        gain_db,
        phase_radians: None,
        group_delay_seconds: None,
    };
    let a = [
        bin(0.0, Some(0.0)),
        bin(10.0, Some(0.0)),
        bin(20.0, Some(0.0)),
    ];
    let b = [
        bin(0.0, Some(0.002)),
        bin(10.0, Some(0.024)),
        bin(20.0, None),
    ];
    let c = [
        bin(0.0, Some(0.004)),
        bin(10.0, Some(0.002)),
        bin(20.0, Some(0.0)),
    ];
    let result = summarize_gain_repeats([&a, &b, &c]).unwrap();
    assert_eq!(
        result,
        [
            RepeatedGain::Measured {
                gain_db: 0.002,
                spread_db: 0.004
            },
            RepeatedGain::Varying { spread_db: 0.024 },
            RepeatedGain::Unavailable
        ]
    );
    let mut mismatched = c;
    mismatched[1].hz = 11.0;
    assert_eq!(
        summarize_gain_repeats([&a, &b, &mismatched]),
        Err(ResponseError::Invalid)
    );
}

#[test]
fn sparse_sweep_response_does_not_bridge_a_gap_for_phase_or_group_delay() {
    const N: usize = 128;
    let stimulus = (0..N)
        .map(|i| {
            let angle = TAU * i as f64 / N as f64;
            ((8.0 * angle).sin() + (16.0 * angle).sin()) as f32
        })
        .collect::<Vec<_>>();
    let captured = (0..N)
        .map(|i| stimulus[(i + N - 3) % N])
        .collect::<Vec<_>>();
    let bins = deconvolve_response(&stimulus, &captured, 48_000, PhaseBasis::Raw).unwrap();
    for i in [8, 16] {
        assert!(bins[i].gain_db.unwrap().abs() < 0.01);
        assert!(bins[i].phase_radians.is_some());
        assert_eq!(bins[i].group_delay_seconds, None);
    }
    assert!(bins[9..16].iter().all(|bin| bin.gain_db.is_none()
        && bin.phase_radians.is_none()
        && bin.group_delay_seconds.is_none()));
}

#[test]
fn actual_sweep_and_equal_level_capture_follow_the_same_unity_curve() {
    use crate::measure_probe_signal::{Probe, ProbePlan, RESPONSE_FRAMES};
    let source = ProbePlan {
        rate_hz: 48_000,
        seed: 1,
        sync_peak_dbfs: None,
        probe: Probe::Sweep { peak_dbfs: -18.0 },
    }
    .build_offline()
    .unwrap();
    let input = source.samples();
    assert_eq!(input.len(), RESPONSE_FRAMES as usize);
    let unity = deconvolve_response(input, input, 48_000, PhaseBasis::Raw).unwrap();
    let captured = input.iter().map(|&sample| sample * 0.5).collect::<Vec<_>>();
    let first = deconvolve_response(input, &captured, 48_000, PhaseBasis::Raw).unwrap();
    for frequency in [100.0, 1_000.0, 5_000.0, 10_000.0] {
        let index = (frequency * input.len() as f64 / 48_000.0_f64).round() as usize;
        let known_gain = 20.0 * 0.5_f64.log10();
        assert!(unity[index].gain_db.unwrap().abs() <= 0.01);
        assert!(unity[index].phase_radians.unwrap().abs().to_degrees() <= 0.1);
        assert!((first[index].gain_db.unwrap() - known_gain).abs() <= 0.05);
        assert!(first[index].phase_radians.unwrap().abs().to_degrees() <= 0.1);
        assert!(first[index].group_delay_seconds.unwrap().abs() <= 1e-8);
    }
}

#[test]
fn product_stepped_probe_keeps_each_settled_compressor_level_and_repeat_spread() {
    use crate::measure_probe_signal::{LevelStep, Probe, ProbePlan};

    const RATE: u32 = 48_000;
    const FRAMES: usize = 480;
    const SETTLED: usize = 240;
    let level_pairs_dbfs: [(f64, f64); 4] = [
        (-30.0, -30.0),
        (-18.0, -18.0),
        (-12.0, -16.5),
        (-6.0, -15.0),
    ];
    let steps = level_pairs_dbfs.map(|(peak_dbfs, _)| LevelStep {
        frames: FRAMES as u32,
        peak_dbfs,
    });
    let plan = ProbePlan {
        rate_hz: RATE,
        seed: 1,
        sync_peak_dbfs: Some(-30.0),
        probe: Probe::Steps {
            hz: 1_000.0,
            steps: &steps,
        },
    };
    let inputs = std::array::from_fn::<_, 3, _>(|_| plan.build_offline().unwrap());
    let mut measured = [[0.0_f64; 3]; 4];
    let peak_to_rms_db = 10.0 * 2.0_f64.log10();

    for (take, input) in inputs.iter().enumerate() {
        assert_ne!(input.sync_frames(), 0);
        let body = &input.samples()[input.sync_frames()..];
        assert_eq!(body.len(), FRAMES * steps.len());
        // Capture a new buffer for every take. The first five cycles of each
        // step represent settling, not steady gain. Do not mix them, the
        // sync prefix, or neighboring levels into the measured RMS.
        let captured = body
            .as_chunks::<FRAMES>()
            .0
            .iter()
            .zip(level_pairs_dbfs)
            .flat_map(|(step, (pre_peak, post_peak))| {
                let gain = 10.0_f64.powf((post_peak - pre_peak) / 20.0);
                step.iter().enumerate().map(move |(frame, &sample)| {
                    let scalar = if frame < SETTLED { 0.5 } else { gain };
                    (f64::from(sample) * scalar) as f32
                })
            })
            .collect::<Vec<_>>();
        for (step, (pre_peak, post_peak)) in level_pairs_dbfs.into_iter().enumerate() {
            let end = (step + 1) * FRAMES;
            let interval = step * FRAMES + SETTLED..end;
            let gain = static_gain(&body[interval.clone()], &captured[interval]).unwrap();
            assert!((gain.input_rms_dbfs - (pre_peak - peak_to_rms_db)).abs() < 0.01);
            assert!((gain.output_rms_dbfs - (post_peak - peak_to_rms_db)).abs() < 0.05);
            assert!((gain.gain_db - (post_peak - pre_peak)).abs() < 0.05);
            measured[step][take] = gain.gain_db;
        }
    }
    for takes in measured {
        let lo = takes.into_iter().fold(f64::INFINITY, f64::min);
        let hi = takes.into_iter().fold(f64::NEG_INFINITY, f64::max);
        assert!(hi - lo < 0.01);
    }
}

// Synthetic oracle only: actual AUTO recipe builder and qualified spectral resolver;
// it does not create a host run, a capture proof, or admission to any real output.
#[test]
fn auto_resolved_sweep_qualified_eq_and_unity_oracles() {
    use crate::measure_auto_inventory::session::{Cell, Family};
    use crate::measure_probe_signal::program::resolve_cell;
    use std::num::NonZeroU64;

    let rate = 48_000_u32;
    let id = NonZeroU64::new(17).unwrap();
    let resolved = resolve_cell(Cell::Single(Family::Sweep), rate, id, 100, -1.0).unwrap();
    let pre = resolved.program.table().samples();
    assert_eq!(
        pre.len(),
        crate::measure_probe_signal::RESPONSE_FRAMES as usize
    );
    let separate_floor = SweepNoiseFloor::from_quiet([[QuietFloor::VerifiedZero; 2]; 3]).unwrap();
    let quiet = qualified_sweep_response(pre, pre, rate, PhaseBasis::Raw, separate_floor).unwrap();
    let center = (1000.0 * pre.len() as f64 / f64::from(rate)).round() as usize;
    assert!(quiet[center].gain_db.unwrap().abs() <= 0.01);
    assert!(quiet[center].phase_radians.unwrap().abs().to_degrees() <= 0.1);
    assert!(
        quiet[center].group_delay_seconds.is_none(),
        "group delay uses a different qualified method"
    );

    // Independent causal peaking EQ at 1 kHz, Q=1, +6 dB, no preservation
    // of states across takes. Control deliberately perturb one take below.
    let w = TAU * 1_000.0 / f64::from(rate);
    let g = 10.0_f64.powf(6.0 / 40.0);
    let alpha = w.sin() / 2.0;
    let normalizer = 1.0 + alpha / g;
    let b = [1.0 + alpha * g, -2.0 * w.cos(), 1.0 - alpha * g].map(|x| x / normalizer);
    let a = [-2.0 * w.cos(), 1.0 - alpha / g].map(|x| x / normalizer);
    let take = |additional_gain_db: f64| {
        let mut y = vec![0.0_f64; pre.len()];
        for i in 0..pre.len() {
            y[i] = b[0] * f64::from(pre[i])
                + i.checked_sub(1)
                    .map_or(0.0, |j| b[1] * f64::from(pre[j]) - a[0] * y[j])
                + i.checked_sub(2)
                    .map_or(0.0, |j| b[2] * f64::from(pre[j]) - a[1] * y[j]);
        }
        let post: Vec<f32> = y
            .into_iter()
            .map(|x| (x * 10.0_f64.powf(additional_gain_db / 20.0)) as f32)
            .collect();
        qualified_sweep_response(pre, &post, rate, PhaseBasis::Raw, separate_floor).unwrap()
    };
    let runs = [take(0.0), take(0.0), take(0.0)];
    for run in &runs {
        assert!((run[center].gain_db.unwrap() - 6.0).abs() <= 0.05);
    }
    let stable = summarize_gain_repeats([&runs[0], &runs[1], &runs[2]]).unwrap();
    assert!(matches!(stable[center], RepeatedGain::Measured { spread_db, .. } if spread_db < 0.01));
    let altered = take(0.011);
    let varying = summarize_gain_repeats([&runs[0], &runs[1], &altered]).unwrap();
    assert!(matches!(varying[center], RepeatedGain::Varying { spread_db } if spread_db >= 0.01));
}

#[test]
fn auto_resolved_static_comp_uses_documented_peak_inputs_and_settled_rms() {
    use crate::measure_auto_inventory::session::Cell;
    use crate::measure_probe_signal::program::resolve_cell;
    use std::num::NonZeroU64;

    // Offline ideal 4:1 transfer at -18 dBFS with no makeup and no implicit pad.
    for (level, expected_difference) in [(-3000, 0.0), (-1800, 0.0), (-1200, -4.5), (-600, -9.0)] {
        let resolved = resolve_cell(
            Cell::Static(level),
            48_000,
            NonZeroU64::new(17).unwrap(),
            100,
            -1.0,
        )
        .unwrap();
        let pre = resolved.program.table().samples();
        // The loud levels last two seconds, so that a slow release has settled.
        assert_eq!(pre.len(), if level < -1200 { 48_000 } else { 96_000 });
        assert_eq!(resolved.recipe.actual_hz, 1_000.0);
        let settled = &pre[pre.len() - 24_000..];
        let x_db = f64::from(level) / 100.0;
        let out_db = if x_db < -18.0 {
            x_db
        } else {
            -18.0 + (x_db + 18.0) / 4.0
        };
        let gain = 10.0_f64.powf((out_db - x_db) / 20.0);
        let post: Vec<f32> = settled
            .iter()
            .map(|s| (f64::from(*s) * gain) as f32)
            .collect();
        let observed = static_gain(settled, &post).unwrap();
        assert!((observed.input_rms_dbfs - (x_db - 10.0 * 2.0_f64.log10())).abs() < 0.01);
        assert!((observed.gain_db - expected_difference).abs() <= 0.05);
    }
}

// Independent phase expectation from three adjacent exact-frequency components.
// Alignment must not mask a polarity inversion or a one-sample clock error.
#[test]
fn comparison_of_phase_bases_keeps_polarity_and_detects_wrong_timing_reference() {
    const N: usize = 4096;
    const RATE: u32 = 48_000;
    const LAG: f64 = 7.25;
    const LOW: usize = 751;
    let angle = |index: f64, k: usize| TAU * index * k as f64 / N as f64;
    let input = |index: f64| {
        0.10 * (angle(index, LOW).sin() + angle(index, LOW + 1).cos() + angle(index, LOW + 2).sin())
    };
    let reference: Vec<f32> = (0..N).map(|i| input(i as f64) as f32).collect();
    let inverted: Vec<f32> = (0..N)
        .map(|i| (-0.5 * input(i as f64 - LAG)) as f32)
        .collect();
    let at = |basis| deconvolve_response(&reference, &inverted, RATE, basis).unwrap();
    let raw = at(PhaseBasis::Raw);
    let aligned = at(PhaseBasis::Aligned { delay_samples: LAG });
    let wrong = at(PhaseBasis::Aligned {
        delay_samples: LAG - 1.0,
    });
    let phase_error = |got: f64, want: f64| {
        let error = got - want;
        error.sin().atan2(error.cos()).abs()
    };
    for k in [LOW, LOW + 1, LOW + 2] {
        assert!((raw[k].gain_db.unwrap() - 20.0 * 0.5_f64.log10()).abs() < 0.01);
        assert!((raw[k].gain_db.unwrap() - aligned[k].gain_db.unwrap()).abs() < 0.01);
        assert!(phase_error(raw[k].phase_radians.unwrap(), PI - angle(LAG, k)) < 0.001);
        assert!(phase_error(aligned[k].phase_radians.unwrap(), PI) < 0.001);
        assert!(phase_error(wrong[k].phase_radians.unwrap(), PI) > 1.0);
    }
    assert!((raw[LOW + 1].group_delay_seconds.unwrap() - LAG / f64::from(RATE)).abs() < 1e-8);
}

// Closed-form oracle for a cascade that is not a pure gain or a pure delay.
// h[n]=g(0.75 d[n-D] + 0.25 d[n-D-1]); the fixture itself does
// not use the implementation's FFT, lag estimator, or a DAW plug-in.
#[test]
fn combined_fir_gain_delay_keeps_raw_and_aligned_units_across_rates() {
    const N: usize = 4096;
    const GAIN: f64 = 0.5;
    const DELAY: usize = 137;
    let mut pre = vec![0.0f32; N];
    pre[0] = 0.125;
    let mut post = vec![0.0f32; N];
    post[DELAY] = pre[0] * (GAIN * 0.75) as f32;
    post[DELAY + 1] = pre[0] * (GAIN * 0.25) as f32;
    for rate in [44_100, 48_000, 96_000] {
        let raw = deconvolve_response(&pre, &post, rate, PhaseBasis::Raw).unwrap();
        let aligned = deconvolve_response(
            &pre,
            &post,
            rate,
            PhaseBasis::Aligned {
                delay_samples: DELAY as f64,
            },
        )
        .unwrap();
        assert_eq!(raw.len(), N / 2 + 1);
        assert_eq!(aligned.len(), N / 2 + 1);
        for k in [31, 127, 509, 953, 1401] {
            let w = TAU * k as f64 / N as f64;
            let (re, im) = (0.75 + 0.25 * w.cos(), -0.25 * w.sin());
            let expected_gain = 20. * (GAIN * re.hypot(im)).log10();
            let angle = im.atan2(re);
            let eq_gd_samples = (0.25 * 0.75 * w.cos() + 0.25_f64.powi(2)) / (re * re + im * im);
            let wrap = |v: f64| v.sin().atan2(v.cos());
            // Exact binary impulse coefficients, with the numerical tolerances many orders
            // above binary64 FFT error but below the nearest pure-gain/zero-phase model.
            const GAIN_DB: f64 = 0.0002;
            const PHASE_RAD: f64 = 0.0001;
            const GROUP_DELAY_SAMPLES: f64 = 0.001;
            assert!((20. * GAIN.log10() - expected_gain).abs() > GAIN_DB);
            assert!(wrap(angle).abs() > PHASE_RAD);
            assert!(wrap(2. * angle).abs() > PHASE_RAD);
            assert!(eq_gd_samples.abs() > GROUP_DELAY_SAMPLES);
            for (row, delay) in [(&raw[k], DELAY as f64), (&aligned[k], 0.)] {
                assert_eq!(row.hz, f64::from(rate) * k as f64 / N as f64);
                let phase = angle - w * delay;
                let gd = delay + eq_gd_samples;
                assert!((row.gain_db.unwrap() - expected_gain).abs() <= GAIN_DB);
                assert!(wrap(row.phase_radians.unwrap() - phase).abs() < PHASE_RAD);
                assert!(
                    (row.group_delay_seconds.unwrap() * f64::from(rate) - gd).abs()
                        < GROUP_DELAY_SAMPLES
                );
                if delay != 0. {
                    let wrong_rate = if rate == 48_000 { 96_000 } else { 48_000 };
                    assert!(wrap(2. * w * delay).abs() > PHASE_RAD);
                    assert!(
                        (gd * f64::from(wrong_rate) / f64::from(rate) - gd).abs()
                            > GROUP_DELAY_SAMPLES
                    );
                }
            }
        }
    }
}
