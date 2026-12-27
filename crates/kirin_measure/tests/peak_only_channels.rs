//! Peak だけを読む計器は、K の重みを通さなくても Peak が 1 bit も変わらない事。
use ebur128::{Channel, EbuR128, Mode};

fn signal(kind: usize, frames: usize, channels: usize) -> Vec<f64> {
    let mut seed = 11u32;
    (0..frames * channels)
        .map(|n| {
            let (i, c) = (n / channels, n % channels);
            seed = seed.wrapping_mul(1_664_525).wrapping_add(1_013_904_223);
            let noise = f64::from(seed >> 8) / 16_777_216.0 - 0.5;
            let tone = (i as f64 * (0.13 + 0.21 * c as f64)).sin();
            match kind {
                0 => 0.5 * tone + 0.2 * noise,
                1 => 1.8 * noise,
                2 if i == frames / 2 + c => 0.9,
                2 => 0.0,
                3 => 1.0e-7 * (tone + noise),
                // 標本の間に山がある形。
                _ => (std::f64::consts::FRAC_PI_2 * i as f64 + std::f64::consts::FRAC_PI_4).sin(),
            }
        })
        .collect()
}

#[test]
fn a_peak_only_meter_needs_no_channel_weighting() {
    let surround = [
        Channel::Left,
        Channel::Right,
        Channel::Center,
        Channel::Unused,
        Channel::LeftSurround,
        Channel::RightSurround,
    ];
    let maps: [&[Channel]; 4] = [
        &[Channel::Left],
        &[Channel::DualMono],
        &surround[..2],
        &surround,
    ];
    for rate in [44_100u32, 48_000, 96_000, 192_000] {
        for map in maps {
            let channels = map.len();
            for kind in 0..5 {
                let pcm = signal(kind, 24_000, channels);
                let meter = |map: &[Channel]| {
                    let mut meter = EbuR128::new(channels as u32, rate, Mode::TRUE_PEAK).unwrap();
                    meter.drop_loudness_lowpass();
                    meter.set_channel_map(map).unwrap();
                    meter
                };
                let mut mapped = meter(map);
                let mut unused = meter(&vec![Channel::Unused; channels]);
                for (index, chunk) in pcm.chunks(4_800 * channels).enumerate() {
                    for meter in [&mut mapped, &mut unused] {
                        meter.add_frames_f64(chunk).unwrap();
                        if index == 2 {
                            meter.cut_preserving_measurements();
                        }
                    }
                    let at = format!("{rate} {channels} {kind} {index}");
                    for c in 0..channels as u32 {
                        let bits = |meter: &EbuR128| {
                            [
                                meter.prev_true_peak(c).unwrap().to_bits(),
                                meter.true_peak(c).unwrap().to_bits(),
                                meter.sample_peak(c).unwrap().to_bits(),
                            ]
                        };
                        assert_eq!(bits(&mapped), bits(&unused), "{at} {c}");
                    }
                }
            }
        }
    }
}
