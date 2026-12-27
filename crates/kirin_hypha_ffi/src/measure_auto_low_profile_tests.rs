use super::*;

const RATE: u32 = 48_000;

fn wave(input: impl Fn(f64) -> (f64, f64)) -> (Vec<f32>, Vec<f32>) {
    let mut left = Vec::new();
    let mut stereo = Vec::new();
    for n in 0..RATE {
        let theta = std::f64::consts::TAU * CARRIER as f64 * f64::from(n) / f64::from(RATE);
        let (l, r) = input(theta);
        left.push(l as f32);
        stereo.extend([l as f32, r as f32]);
    }
    (left, stereo)
}

fn saved_rows(take: &(Vec<f32>, Vec<f32>)) -> Vec<Metric> {
    profile(
        std::array::from_fn(|_| ProfileTake {
            post: &take.0,
            stereo_post: &take.1,
            channels: 2,
        }),
        RATE,
        true,
    )
}

fn expect_value(rows: &[Metric], name: &str, expected: f64, tolerance: f64) {
    let row = rows.iter().find(|r| r.name == name).unwrap();
    assert!((row.value.unwrap() - expected).abs() <= tolerance);
    assert_eq!(row.state, Measured);
}
fn none(rows: &[Metric], name: &str) {
    let row = rows.iter().find(|r| r.name == name).unwrap();
    assert_eq!(row.value, None);
    assert_eq!(row.state, NotMeasured);
}

#[test]
fn ordinary_low_band_rows_keep_units_and_no_unwitnessed_number() {
    let dry = wave(|t| (t.sin() * 0.1, t.sin() * 0.1));
    let pass = saved_rows(&dry);
    // This item saves only what it reads: no placeholder row for the three
    // results of the separate low takes.
    assert_eq!(
        pass.iter().map(|r| r.name).collect::<Vec<_>>(),
        ["low_mono_sum", "waveform_bias"]
    );
    expect_value(&pass, "low_mono_sum", 0.0, 0.001);
    expect_value(&pass, "waveform_bias", 0.0, 0.001);

    // A steady 80 Hz high-pass response at the known carrier does not cause
    // mono loss or DC by itself. This exercises the output section only.
    let hpf = wave(|t| {
        let ratio = 80. / CARRIER as f64;
        let y = 0.1 * (t + ratio.atan()).sin() / (1. + ratio * ratio).sqrt();
        (y, y)
    });
    let hp = saved_rows(&hpf);
    expect_value(&hp, "low_mono_sum", 0.0, 0.001);
    expect_value(&hp, "waveform_bias", 0.0, 0.001);

    let left_only = wave(|t| (t.sin() * 0.1, 0.));
    none(&saved_rows(&left_only), "low_mono_sum");
    let opposite = wave(|t| (t.sin() * 0.1, -t.sin() * 0.1));
    let opposite = saved_rows(&opposite);
    none(&opposite, "low_mono_sum");
    assert!(opposite[0].basis.contains("complete_cancellation"));

    let up = wave(|t| (0.05 + t.sin() * 0.1, t.sin() * 0.1));
    let biased = saved_rows(&up);
    expect_value(&biased, "waveform_bias", 0.05, 0.001);
    expect_value(&biased, "low_mono_sum", 0.0, 0.001); // Do not count DC as mono energy.
}

#[test]
fn a_changing_offset_is_not_saved_as_zero_bias() {
    let mut drift = wave(|t| (t.sin() * 0.1, t.sin() * 0.1));
    for (i, left) in drift.0.iter_mut().enumerate() {
        *left += if i < RATE as usize / 2 { 0.05 } else { -0.05 };
    }
    none(&saved_rows(&drift), "waveform_bias");
}

/// A pure tone has no bias at any starting phase; a moving offset still refuses.
#[test]
fn bias_is_read_over_whole_cycles_at_every_phase() {
    for degrees in (0..360).step_by(15) {
        let phase = f64::from(degrees).to_radians();
        let tone = wave(|t| ((t + phase).sin() * 0.2, (t + phase).sin() * 0.2));
        expect_value(&saved_rows(&tone), "waveform_bias", 0.0, 0.0005);
    }
    let cycles = std::f64::consts::TAU * CARRIER as f64;
    let moving = wave(|t| {
        let y = t.sin() * 0.1 + 0.01 * t / cycles;
        (y, y)
    });
    none(&saved_rows(&moving), "waveform_bias");
}
