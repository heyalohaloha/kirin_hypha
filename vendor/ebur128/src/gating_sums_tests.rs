use super::*;
use crate::ebur128::{EbuR128, Mode};
use crate::filter::Filter;

fn signal(seed: &mut u64, position: usize, rate: u32) -> f64 {
    *seed ^= *seed << 13;
    *seed ^= *seed >> 7;
    *seed ^= *seed << 17;
    let noise = (*seed >> 11) as f64 / (1u64 << 53) as f64 * 2.0 - 1.0;
    // Loud, very quiet, silent, loud again: sums whose rounding would show any change of order.
    match position / (rate as usize * 5 / 4) % 4 {
        0 => noise * 0.9,
        1 => noise * 1.0e-9,
        2 => 0.0,
        _ => noise * 0.3 + 0.2,
    }
}

const MAPS: [&[Channel]; 6] = [
    &[Channel::Left],
    &[Channel::DualMono],
    &[Channel::Left, Channel::Right],
    &[Channel::Unused, Channel::Right],
    &[Channel::Left, Channel::Right, Channel::LeftSurround],
    &[
        Channel::Left,
        Channel::Right,
        Channel::Center,
        Channel::Unused,
        Channel::LeftSurround,
        Channel::RightSurround,
    ],
];

#[test]
fn block_energy_has_the_bits_of_the_plain_summation() {
    let mut seed = 0x9e37_79b9_7f4a_7c15;
    for map in MAPS {
        let stride = 1003;
        let audio: Vec<f64> = (0..stride * map.len())
            .map(|i| signal(&mut seed, i, 400))
            .collect();
        for index in [0, 1, 127, 400, 401, 999, 1003] {
            for frames in [1, 2, 400, 1003] {
                let plain = Filter::calc_gating_block(frames, &audio, index, map);
                assert_eq!(
                    block_energy(frames, &audio, index, map).to_bits(),
                    plain.to_bits()
                );
            }
        }
    }
}

#[test]
fn whole_buffer_has_the_bits_of_the_plain_summation_after_any_rewrite() {
    let mut seed = 0x1234_5678_9abc_def1;
    for map in MAPS {
        let segment = 37;
        let stride = LRA_WINDOW_100MS * segment;
        let mut audio: Vec<f64> = (0..stride * map.len())
            .map(|i| signal(&mut seed, i, 400))
            .collect();
        let mut sums = GatingSums::new(map.len() as u32, segment);
        for step in 0..400 {
            let start = (step * 53) % stride;
            let end = (start + [1, 36, 37, 38, 200][step % 5]).min(stride);
            sums.touched(start);
            for c in 0..map.len() {
                for frame in &mut audio[c * stride + start..c * stride + end] {
                    *frame = signal(&mut seed, step * 40, 400);
                }
            }
            if step % 3 == 0 {
                continue; // several writes between two readings
            }
            let plain = Filter::calc_gating_block(stride, &audio, end, map);
            assert_eq!(
                sums.whole_buffer(&audio, map).unwrap().to_bits(),
                plain.to_bits()
            );
        }
        assert!(sums
            .whole_buffer(&audio[..audio.len() - map.len()], map)
            .is_none());
    }
}

/// The meter's own gate energies against a plain summation of the same buffer, at every hop: rates whose
/// 100 ms is not a tenth of the buffer, callback sizes, cuts, resets and a changed channel map included.
#[test]
fn the_meter_keeps_every_gate_energy() {
    let mut seed = 0xfeed_beef_dead_1357;
    for (rate, channels) in [
        (8_000, 1),
        (11_025, 2),
        (22_052, 2),
        (44_100, 2),
        (48_000, 2),
        (48_000, 6),
    ] {
        let mut meter = EbuR128::new(channels, rate, Mode::I | Mode::LRA | Mode::S).unwrap();
        meter.watch_gates();
        let mut position = 0;
        let mut turn = 0;
        while position < rate as usize * 9 {
            let frames = [1, 48, 512, 1024, 4801, 333][turn % 6];
            let block: Vec<f64> = (0..frames * channels as usize)
                .map(|i| signal(&mut seed, position + i, rate))
                .collect();
            meter.add_frames_f64(&block).unwrap();
            position += frames;
            turn += 1;
            match turn {
                900 => meter.cut_preserving_measurements(),
                1500 => meter.set_channel(0, Channel::Unused).unwrap(),
                1700 => meter.set_channel(0, Channel::Left).unwrap(),
                2000 => meter.reset(),
                _ => {}
            }
        }
        let (gates, different) = meter.watched_gates();
        assert!(gates > 60, "{} gates at {} Hz", gates, rate);
        assert_eq!(
            different, 0,
            "{} Hz, {} channels, {} gates",
            rate, channels, gates
        );
    }
}
