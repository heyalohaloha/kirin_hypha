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
