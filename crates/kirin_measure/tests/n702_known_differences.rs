//! Synthetic oracle: steady 48 kHz, saturated-free doubles. No DAW, UI or audio device.
//! The three numerical backends share exact signal pairs, not pre-entered gain values.
use kirin_measure::{
    channel_layout::LayoutId,
    measure_offline::{
        harmonics::Repeatability,
        level_frequency::{level_frequency_point, GridKey, GridTake},
    },
    measure_probe_level::capture_level,
    measure_probe_response::static_gain,
};
const RATE: usize = 48_000;
const N: usize = RATE / 2;
#[derive(Clone, Copy)]
enum Fx {
    Gain,
    Bell,
    Comp,
}
fn process(fx: Fx, input: &[f64]) -> Vec<f64> {
    match fx {
        Fx::Gain => input.iter().map(|x| x * 10f64.powf(-6.0 / 20.0)).collect(),
        Fx::Bell => {
            // RBJ peaking EQ: centre 1 kHz, Q=1, gain +3 dB. Keep state through warmup.
            let w = std::f64::consts::TAU * 1000.0 / RATE as f64;
            let a = 10f64.powf(3.0 / 40.0);
            let alpha = w.sin() / 2.0;
            let d0 = 1.0 + alpha / a;
            let c = -2.0 * w.cos();
            let (mut x1, mut x2, mut y1, mut y2) = (0.0, 0.0, 0.0, 0.0);
            input
                .iter()
                .map(|&x| {
                    let y = ((1.0 + alpha * a) * x + c * x1 + (1.0 - alpha * a) * x2
                        - c * y1
                        - (1.0 - alpha / a) * y2)
                        / d0;
                    x2 = x1;
                    x1 = x;
                    y2 = y1;
                    y1 = y;
                    y
                })
                .collect()
        }
        Fx::Comp => {
            // A block-RMS detector calibrated to sine peak. No makeup/knee or transients claim.
            // The gain is driven by the signal, not by the expected test result.
            input
                .as_chunks::<48>()
                .0
                .iter()
                .flat_map(|b| {
                    let envelope = (2.0 * b.iter().map(|x| x * x).sum::<f64>() / 48.0).sqrt();
                    let over = (20.0 * envelope.log10() + 24.0).max(0.0);
                    let gain = 10f64.powf(-over * (1.0 - 1.0 / 4.0) / 20.0);
                    b.iter().map(move |s| s * gain)
                })
                .collect()
        }
    }
}
fn pair(fx: Fx, hz: usize, peak_db: f64, phase: f64) -> (Vec<f64>, Vec<f64>) {
    let amp = 10f64.powf(peak_db / 20.0);
    let pre: Vec<_> = (0..2 * N)
        .map(|i| amp * (std::f64::consts::TAU * hz as f64 * i as f64 / RATE as f64 + phase).sin())
        .collect();
    let post = process(fx, &pre);
    (pre[N..].to_vec(), post[N..].to_vec())
}
fn near(a: f64, w: f64, t: f64) {
    assert!(a.is_finite() && (a - w).abs() <= t, "got {a} vs {w} ±{t}");
}
#[test]
fn known_gain_eq_and_compressor_have_distinct_measurable_signatures() {
    for (case, fx, hz, level, expected) in [
        ("gain", Fx::Gain, 1000, -18.0, -6.0),
        ("eq_low", Fx::Bell, 250, -18.0, 0.201810),
        ("eq_centre", Fx::Bell, 1000, -18.0, 3.0),
        ("eq_high", Fx::Bell, 4000, -18.0, 0.193302),
        ("comp_below", Fx::Comp, 1000, -30.0, 0.0),
        ("comp_at", Fx::Comp, 1000, -24.0, 0.0),
        ("comp_above", Fx::Comp, 1000, -18.0, -4.5),
        ("comp_loud", Fx::Comp, 1000, -6.0, -13.5),
    ] {
        let trials: Vec<_> = [0.0, 0.4, 0.9]
            .iter()
            .map(|&p| pair(fx, hz, level, p))
            .collect();
        let grid = level_frequency_point(
            GridKey {
                bin: hz * N / RATE,
                input_mdbfs: (level * 1000.0) as i32,
            },
            RATE as f64,
            std::array::from_fn(|i| GridTake {
                capture_id: i as u128 + 1,
                recipe_id: 1,
                pre: &trials[i].0,
                post: &trials[i].1,
                quiet_post: None,
            }),
        )
        .unwrap();
        let Repeatability::Measured {
            db: auto,
            spread_db,
        } = grid.gain
        else {
            panic!("no measured grid gain: {grid:?}")
        };
        near(spread_db, 0.0, 0.01);
        let data = |v: &[f64]| v.iter().map(|&s| s as f32).collect::<Vec<_>>();
        let (a, b) = (data(&trials[0].0), data(&trials[0].1));
        let signal = static_gain(&a, &b).unwrap().gain_db;
        let momentary = |v: &[f32]| {
            capture_level(RATE as u32, LayoutId::Mono, v)
                .unwrap()
                .final_lufs_m
                .unwrap()
        };
        let sound = momentary(&b) - momentary(&a);
        near(auto, expected, 0.05);
        near(signal, expected, 0.05);
        near(sound, expected, 0.1);
        println!("OBS {case} {hz} {level} {expected} {auto:.6} {signal:.6} {sound:.6}");
    }
}
#[test]
fn same_stereo_audio_at_three_rates_has_zero_measured_difference() {
    for rate in [44_100u32, 48_000, 96_000] {
        let samples: Vec<f32> = (0..rate)
            .flat_map(|frame| {
                let phase = std::f64::consts::TAU * 1000.0 * f64::from(frame) / f64::from(rate);
                [
                    (0.17 * phase.sin()) as f32,
                    (0.08 * (phase + 0.3).sin()) as f32,
                ]
            })
            .collect();
        let measured = |pcm: &[f32]| {
            capture_level(rate, LayoutId::Stereo, pcm)
                .unwrap()
                .final_lufs_m
                .expect("one second of audio")
        };
        let post = samples.clone();
        near(measured(&post) - measured(&samples), 0.0, 1e-9);
        let changed: Vec<_> = post.iter().map(|&sample| sample * 0.5).collect();
        near(
            measured(&changed) - measured(&samples),
            -6.020_599_913,
            0.002,
        );
    }
}

#[test]
fn silence_and_missing_capture_are_not_zero_gain_or_zero_loudness() {
    let quiet = vec![0f32; N];
    let q = vec![0f64; N];
    assert!(static_gain(&quiet, &quiet).is_err());
    assert!(static_gain(&quiet, &quiet[1..]).is_err());
    assert!(capture_level(RATE as u32, LayoutId::Mono, &quiet)
        .unwrap()
        .final_lufs_m
        .is_none());
    assert!(capture_level(RATE as u32, LayoutId::Mono, &quiet[..100]).is_err());
    assert!(level_frequency_point(
        GridKey {
            bin: 500,
            input_mdbfs: -18000
        },
        RATE as f64,
        std::array::from_fn(|i| GridTake {
            capture_id: i as u128 + 1,
            recipe_id: 1,
            pre: &q,
            post: &q,
            quiet_post: None
        })
    )
    .is_err());
    println!("CONTROL silence/missing: no numeric gain or loudness");
}
