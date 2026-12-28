// 期待の値は scripts/measure_truth/record_truth.py と同じ式で、この試験の中で作る。
// 製品の係数も計測の部品も使わない（BS.1770 の式と 48 kHz の表の係数だけ）。
// 48 kHz を超える率は BS.1770-6 の低域通過（24 kHz、窓付き sinc）を通してから測る。その遅れのため、
// 区間の最後の 1 sample の力は 400 ms の窓に入らない（期待も値なし）。
use kirin_measure::{channel_layout::ChannelLayout, MeterSession};

const RATES: [u32; 6] = [44_100, 48_000, 88_200, 96_000, 176_400, 192_000];
/// 48 kHz の K 特性の 2 段（分子・分母）。
const STAGES_48: [([f64; 3], [f64; 3]); 2] = [
    (
        [1.53512485958697, -2.69169618940638, 1.19839281085285],
        [1., -1.69065929318241, 0.73248077421585],
    ),
    ([1., -2., 1.], [1., -1.99004745483398, 0.99007225036621]),
];

/// 48 kHz の係数を双一次変換で別の率へ移す。
fn stages(rate: u32) -> [([f64; 3], [f64; 3]); 2] {
    if rate == 48_000 {
        return STAGES_48;
    }
    let k = 2. * f64::from(rate);
    let c = (k - 96_000.) / (k + 96_000.);
    let retune = |p: [f64; 3]| {
        let q = [
            p[0] - p[1] * c + p[2] * c * c,
            -2. * p[0] * c + p[1] * (1. + c * c) - 2. * p[2] * c,
            p[0] * c * c - p[1] * c + p[2],
        ];
        [1., q[1] / q[0], q[2] / q[0]]
    };
    let nyquist = |p: [f64; 3]| p[0] - p[1] + p[2];
    STAGES_48.map(|(b, a)| {
        let (num, den) = (retune(b), retune(a));
        let gain = nyquist(b) / nyquist(a) * nyquist(den) / nyquist(num);
        (num.map(|v| v * gain), den)
    })
}

/// 48 kHz を超える率の低域通過（長さは round(300×率/96000) を偶数にして＋1、Blackman-Harris）。
fn lowpass(rate: u32) -> Vec<f64> {
    if rate <= 48_000 {
        return vec![1.];
    }
    let order = (300. * f64::from(rate) / 96_000.).round() as usize;
    let order = order + order % 2;
    let ratio = 48_000. / f64::from(rate);
    (0..=order)
        .map(|n| {
            let x = std::f64::consts::PI * ratio * (n as f64 - (order / 2) as f64);
            let w = std::f64::consts::TAU * n as f64 / order as f64;
            let window =
                0.35875 - 0.48829 * w.cos() + 0.14128 * (2. * w).cos() - 0.01168 * (3. * w).cos();
            ratio * window * if x == 0. { 1. } else { x.sin() / x }
        })
        .collect()
}

/// stereo の両方に 0.9 の 1 sample を置いた時の、K 特性の後の力の累計（1 秒まで）。
fn marker_energy(rate: u32) -> Vec<f64> {
    let mut signal = vec![0_f64; rate as usize];
    let taps = lowpass(rate);
    signal[..taps.len()].copy_from_slice(&taps);
    for (b, a) in stages(rate) {
        let (mut x1, mut x2, mut y1, mut y2) = (0., 0., 0., 0.);
        for value in &mut signal {
            let x = *value;
            let y = b[0] * x + b[1] * x1 + b[2] * x2 - a[1] * y1 - a[2] * y2;
            (x2, x1, y2, y1) = (x1, x, y1, y);
            *value = y;
        }
    }
    let mut total = vec![0.];
    for h in signal {
        total.push(total[total.len() - 1] + h * h * 2. * 0.9 * 0.9);
    }
    total
}

fn loudness(power: f64) -> f64 {
    -0.691 + 10. * power.log10()
}

/// BS.1770 の絶対と相対の gate をかけた integrated。
fn integrated(powers: &[f64]) -> Option<f64> {
    let floor = 10_f64.powf((-70. + 0.691) / 10.);
    let mean = |v: &[f64]| v.iter().sum::<f64>() / v.len() as f64;
    let absolute: Vec<f64> = powers.iter().copied().filter(|p| *p > floor).collect();
    if absolute.is_empty() {
        return None;
    }
    let relative = mean(&absolute) / 10.;
    let gated: Vec<f64> = absolute.into_iter().filter(|p| *p > relative).collect();
    (!gated.is_empty()).then(|| loudness(mean(&gated)))
}

/// 400 ms の窓（100 ms おき）の integrated。印が区間の外なら値は無い。
fn marker_lufs(rate: u32, frames: usize, marker: Option<usize>) -> Option<f64> {
    let marker = marker?;
    let energy = marker_energy(rate);
    let (hop, last) = (rate as usize / 10, rate as usize);
    let powers: Vec<f64> = (0..=frames - 4 * hop)
        .step_by(hop)
        .map(|start| {
            let low = start.saturating_sub(marker).min(last);
            let high = (start + 4 * hop).saturating_sub(marker).min(last);
            (energy[high] - energy[low]) / (4 * hop) as f64
        })
        .collect();
    integrated(&powers)
}

#[test]
fn n1754_record_marker() {
    let mut failed = 0;
    for (rate, seconds, place) in RATES.into_iter().flat_map(|rate| {
        [0.4, 10.0].into_iter().flat_map(move |seconds| {
            ["before", "first", "last", "after"].map(|place| (rate, seconds, place))
        })
    }) {
        let label = format!("{seconds}s-{place}");
        let frames = (f64::from(rate) * seconds).round() as usize;
        // before と after は区間の外なので、ここでは無音。
        let marker = match place {
            "first" => Some(0),
            "last" => Some(frames - 1),
            _ => None,
        };
        let want_peak = marker.map(|_| 20. * 0.9_f64.log10());
        let want_lufs = marker_lufs(rate, frames, marker);
        for block in [32usize, 480, 512, 2048] {
            let mut s = MeterSession::new(rate, ChannelLayout::stereo()).unwrap();
            let mut pos = 0;
            while pos < frames {
                let count = block.min(frames - pos);
                let x = (pos..pos + count)
                    .flat_map(|i| {
                        let v = if Some(i) == marker { 0.9 } else { 0. };
                        [v, v]
                    })
                    .collect::<Vec<_>>();
                assert!(s.push_active(&x));
                pos += count;
            }
            // Watch/session exact paused cutoff. Record drain/IO save separate test.
            s.pause();
            let got = s.snapshot_v2();
            let data = got.session.summary;
            let values = [
                ("true_peak", want_peak, data.max_true_peak, 0.2),
                ("lufs_i", want_lufs, data.lufs_i, 0.1),
            ];
            for (name, expected, actual, tolerance) in values {
                let ok = match (expected, actual) {
                    (Some(a), Some(b)) => (a - b).abs() <= tolerance,
                    (None, None) => true,
                    _ => false,
                };
                failed += usize::from(!ok);
                println!(
                    "RECORD_EDGE\t{rate}\t{label}\t{block}\t{name}\t{expected:?}\t{actual:?}\t{}",
                    if ok { "PASS" } else { "OUT" }
                );
            }
            assert_eq!(got.processed_frames, frames as u64);
            assert_eq!(got.pending_frames, 0);
        }
    }
    assert_eq!(failed, 0);
}

/// EBU Tech 3342 の幅（-70 の絶対と -20 LU の相対の gate、10 % と 95 %）。
fn loudness_range(powers: &[f64]) -> f64 {
    let floor = 10_f64.powf((-70. + 0.691) / 10.);
    let absolute: Vec<f64> = powers.iter().copied().filter(|p| *p >= floor).collect();
    let relative = absolute.iter().sum::<f64>() / absolute.len() as f64 / 100.;
    let mut levels: Vec<f64> = absolute
        .into_iter()
        .filter(|p| *p >= relative)
        .map(|p| 10. * p.log10())
        .collect();
    levels.sort_by(f64::total_cmp);
    let at = |q: f64| levels[(q * (levels.len() - 1) as f64 + 0.5).floor() as usize];
    at(0.95) - at(0.10)
}

// Long real PCM is streamed, never allocated as a three-hour file. Explicit
// supervisor-only run, same 100-ms period repeated, no UI/device/Record save.
#[test]
#[ignore = "long synthetic numerical test on authorized supervisor runner"]
fn n1754_long_pcm_accumulation() {
    use kirin_measure::MeasureEngine;
    let rate: u32 = std::env::var("KIRIN_N1754_LONG_RATE")
        .expect("explicit runner rate")
        .parse()
        .unwrap();
    assert!(matches!(
        rate,
        44100 | 48000 | 88200 | 96000 | 176400 | 192000
    ));
    for minutes in [10_u64, 60, 180] {
        let seconds = minutes * 60;
        let mut engine = MeasureEngine::new(rate, ChannelLayout::stereo()).unwrap();
        let frames = rate as usize / 10;
        let make = |peak: f64| {
            (0..frames)
                .flat_map(|i| {
                    let value =
                        peak * (std::f64::consts::TAU * 1000. * i as f64 / f64::from(rate)).sin();
                    [value, value]
                })
                .collect::<Vec<_>>()
        };
        let high = make(0.1);
        let low = make(0.1 * 10_f64.powf(-10. / 20.));
        for tick in 0..seconds * 10 {
            let x = if tick < seconds * 5 { &high } else { &low };
            let _ = engine.push(x);
        }
        let got = engine.finalize();
        // 前半 -20、後半 -30 LUFS の 100 ms の区切りから、別の式で I と LRA を出す。
        let cells = seconds as usize * 10;
        let cell = |lufs: f64| 10_f64.powf((lufs + 0.691) / 10.);
        let power: Vec<f64> = (0..cells)
            .map(|i| cell(if i < cells / 2 { -20. } else { -30. }))
            .collect();
        let windows = |n: usize| -> Vec<f64> {
            power
                .windows(n)
                .map(|w| w.iter().sum::<f64>() / n as f64)
                .collect()
        };
        let want_i = integrated(&windows(4)).unwrap();
        let want_lra = loudness_range(&windows(30));
        println!(
            "LONG_PCM\t{rate}\t{seconds}\t{want_i}\t{:?}\t{want_lra}\t{:?}",
            got.lufs_i, got.lra
        );
        assert!(got.lufs_i.is_some_and(|v| (v - want_i).abs() <= 0.1));
        assert!(got.lra.is_some_and(|v| (v - want_lra).abs() <= 1.));
    }
}
