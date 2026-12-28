//! 同じ PCM・反転・半分の音量で LEVEL の値がどう変わるかの試験（N1880）。

use super::*;

#[test]
fn n1880_same_pcm_independent_meter_sessions_and_gain_only() {
    for rate in [44_100, 48_000, 96_000, 192_000] {
        for layout in [ChannelLayout::mono(), ChannelLayout::stereo()] {
            let ch = layout.channel_count();
            let audio: Vec<f64> = (0..4 * rate)
                .flat_map(|i| {
                    (0..ch).map(move |c| {
                        0.125
                            * (std::f64::consts::TAU * 1000. * f64::from(i) / f64::from(rate)
                                + c as f64)
                                .sin()
                    })
                })
                .collect();
            let read = |gain: f64| {
                let mut meter = MeterSession::new(rate, layout).unwrap();
                let pcm: Vec<_> = audio.iter().map(|x| x * gain).collect();
                for part in pcm.chunks(256 * ch) {
                    assert!(meter.push_active(part));
                }
                meter.pause();
                meter.snapshot()
            };
            let a = read(1.);
            let b = read(1.);
            let g = read(0.5);
            let inv = read(-1.);
            let vals = |s: &MeterSessionSnapshot| {
                [
                    s.current.lufs_m,
                    s.current.lufs_s,
                    s.current.true_peak,
                    s.current.crest,
                    s.current.psr,
                    s.summary.lufs_i,
                    s.summary.lra,
                    s.summary.max_true_peak,
                    s.plr,
                    s.max_lufs_m,
                ]
            };
            for (i, (x, y)) in vals(&a).into_iter().zip(vals(&b)).enumerate() {
                assert_eq!(
                    x.map(f64::to_bits),
                    y.map(f64::to_bits),
                    "{rate} {ch} metric {i}"
                );
            }
            for (i, (x, y)) in vals(&a).into_iter().zip(vals(&inv)).enumerate() {
                assert!(close(x, y, 1e-10), "{rate} {ch} invert {i}");
            }
            for (i, (x, y)) in vals(&a).into_iter().zip(vals(&g)).enumerate() {
                if let (Some(x), Some(y)) = (x, y) {
                    let delta = if [3, 4, 6, 8].contains(&i) {
                        0.
                    } else {
                        20. * 0.5_f64.log10()
                    };
                    assert!((y - x - delta).abs() <= 0.1, "{rate} {ch} half {i} {x} {y}");
                }
            }
            println!(
                "N1880_METER\t{rate}\t{ch}\t{:?}\t{:?}\t{:?}",
                vals(&a),
                vals(&g),
                vals(&inv)
            );
        }
    }
}
