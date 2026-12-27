//! 大きい音のまま終わる曲（N1862 の head_tail 15 本）の最後の山を、file を読む道が数える事。
//! 相手は、製品と同じ 4 倍・同じ係数の決まりを別に書き、曲の後に無音 32 標本を足した計算。
//! 32 倍の値より 0.11〜0.15 dB 低いのは 4 倍の決まりによる差で、この試験は問わない。
use kirin_measure::reference_gain::visual::VisualMeter;
use std::f64::consts::PI;

/// (rate, recipe, 別計算の True Peak dBTP)
const SONGS: [(u32, usize, f64); 15] = [
    (44100, 0, -9.754753),
    (44100, 1, -9.754753),
    (44100, 3, -9.427219),
    (44100, 4, -9.754753),
    (44100, 5, -9.754753),
    (48000, 0, -9.710519),
    (48000, 1, -9.710519),
    (48000, 3, -9.426884),
    (48000, 4, -9.710519),
    (48000, 5, -9.710519),
    (96000, 0, -9.496170),
    (96000, 1, -9.496170),
    (96000, 3, -9.425520),
    (96000, 4, -9.496170),
    (96000, 5, -9.496170),
];

fn second(rate: u32, kind: usize, amp: f64, prev: f64) -> Vec<f32> {
    let f = if kind == 3 { 80. } else { 1000. };
    (0..rate)
        .flat_map(|i| {
            let t = f64::from(i) / f64::from(rate);
            let frac = (t / 0.02).min(1.);
            let env = prev + (amp - prev) * (0.5 - 0.5 * (PI * frac).cos());
            let tone = 0.7 * (2. * PI * f * t).cos() + 0.3 * (4. * PI * f * t).cos();
            let right = if kind == 4 {
                0.2 * (2. * PI * f * t + PI / 3.).cos()
            } else {
                tone
            };
            [(tone * env) as f32, (right * env) as f32]
        })
        .collect()
}

#[test]
fn file_reading_counts_the_peak_at_the_last_samples() {
    let amps: Vec<Vec<f64>> = include_str!("tail_true_peak_amplitudes.tsv")
        .lines()
        .map(|l| {
            l.split('\t')
                .filter(|v| !v.is_empty())
                .map(|v| v.parse().unwrap())
                .collect()
        })
        .collect();
    let mut bad = Vec::new();
    for (rate, kind, truth) in SONGS {
        let mut a = amps[kind].clone();
        a[0] = 0.3;
        a[179] = 0.3;
        let mut meter = VisualMeter::capture(rate, 2).unwrap();
        let mut prev = 0.;
        for &amp in &a {
            for chunk in second(rate, kind, amp, prev).chunks(8192) {
                assert!(meter.push(chunk));
            }
            prev = amp;
        }
        let before_tp = 20. * meter.maximum_true_peak().log10();
        let before_i = meter.integrated();
        let (i, tp) = meter.seal_capture();
        let tp = 20. * tp.log10();
        println!("TAIL\t{rate}\t{kind}\t{truth}\t{before_tp:.6}\t{tp:.6}\t{i:.9}");
        assert_eq!(i.to_bits(), before_i.to_bits(), "integrated must not move");
        if (tp - truth).abs() > 0.01 {
            bad.push(format!("{rate}/{kind}: {tp} truth {truth}"));
        }
    }
    assert!(bad.is_empty(), "{}", bad.join("\n"));
}
