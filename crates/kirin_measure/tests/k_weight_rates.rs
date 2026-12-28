//! BS.1770: 48 kHz 以外の率も 48 kHz の K 特性と同じ周波数特性で読む。
//! 期待は規格の 48 kHz の係数だけから求める（製品の係数の式は使わない）。
use kirin_measure::{
    channel_layout::{ChannelLayout, LayoutId},
    meter_session::MeterSession,
};
use std::f64::consts::PI;

/// 率と、48 kHz の特性との差の上限（dB）。上限は、率ごとの 1 つの数で RLB の利得をそろえた後に
/// 残る高い側の棚の段の差を 20 Hz〜16 kHz で計算した最大（44.1k 0.00153、88.2k 0.00582、
/// 96k 0.00620、176.4k 0.00765、192k 0.00775）。
const RATES: [(u32, f64); 6] = [
    (44_100, 0.00154),
    (48_000, 0.000_001),
    (88_200, 0.00583),
    (96_000, 0.00621),
    (176_400, 0.00766),
    (192_000, 0.00776),
];

fn itu_48k_gain_db(hz: f64) -> f64 {
    let w = 2.0 * PI * hz / 48_000.0;
    let magnitude = |b: [f64; 3], a: [f64; 3]| {
        let part = |c: [f64; 3]| {
            let re = c[0] + c[1] * w.cos() + c[2] * (2.0 * w).cos();
            let im = c[1] * w.sin() + c[2] * (2.0 * w).sin();
            re.hypot(im)
        };
        part(b) / part(a)
    };
    let shelf = magnitude(
        [1.53512485958697, -2.69169618940638, 1.19839281085285],
        [1.0, -1.69065929318241, 0.73248077421585],
    );
    let high_pass = magnitude([1.0, -2.0, 1.0], [1.0, -1.99004745483398, 0.99007225036621]);
    20.0 * (shelf * high_pass).log10()
}

/// 左右が同じ正弦を seconds 秒。
fn measure(rate: u32, hz: f64, peak: f64, seconds: u32) -> MeterSession {
    let mut session = MeterSession::new(rate, ChannelLayout::by_id(LayoutId::Stereo)).unwrap();
    let pcm: Vec<f64> = (0..u64::from(rate) * u64::from(seconds))
        .flat_map(|n| {
            let phase = 2.0 * PI * hz * n as f64 / f64::from(rate);
            let sample = f64::from((peak * phase.sin()) as f32);
            [sample, sample]
        })
        .collect();
    for chunk in pcm.chunks(1024) {
        assert!(session.push_active(chunk));
    }
    session
}

fn expected_lufs(hz: f64, peak: f64) -> f64 {
    -0.691 + 20.0 * peak.log10() + itu_48k_gain_db(hz)
}

#[test]
fn k_weight_is_the_48k_response_at_every_rate() {
    for (rate, limit) in RATES {
        for hz in [100.0, 1_000.0, 3_000.0, 10_000.0] {
            let got = measure(rate, hz, 0.1, 2).snapshot().current.lufs_m.unwrap();
            let error = got - expected_lufs(hz, 0.1);
            println!("KW\t{rate}\t{hz}\t{got:.6}\t{error:+.6}");
            // 入力を f32 にする丸めは 1e-6 dB より小さい。
            assert!(
                error.abs() <= limit,
                "{rate} Hz rate, {hz} Hz tone: {error}"
            );
        }
    }
}

/// -70 dBFS の 1 kHz は 48 kHz の特性で -69.993 LUFS。絶対門（-70）の上にあるので、
/// どの率でも Integrated と LRA が出る。
#[test]
fn a_tone_just_above_the_absolute_gate_is_counted_at_every_rate() {
    let peak = 10_f64.powf(-70.0 / 20.0);
    for (rate, limit) in RATES {
        let snapshot = measure(rate, 1_000.0, peak, 6).snapshot();
        let integrated = snapshot.summary.lufs_i.expect("integrated");
        println!(
            "KWGATE\t{rate}\t{integrated:.6}\t{:?}",
            snapshot.summary.lra
        );
        assert!((integrated - expected_lufs(1_000.0, peak)).abs() <= limit + 0.000_1);
        assert!(snapshot.summary.lra.is_some_and(|lra| lra.abs() < 0.001));
    }
}
