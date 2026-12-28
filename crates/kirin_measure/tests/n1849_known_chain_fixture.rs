//! N1849 offline coherent Gain/Static analyzer only. Does not create native receipts.
//! 素材はこの場で作る（outbox の N1849 emit.py と同じ式：整数 Hz の 1 秒、f32 の PRE と POST）。
//! 期待値は、製品の解析を使わず、正弦・余弦への射影をこの file で別に計算する。
use kirin_measure::measure_offline::harmonics::analyze_coherent_tone;
use std::f64::consts::PI;

#[derive(Clone, Copy, Debug)]
enum Chain {
    Identity,
    GainHalf,
    Tanh2,
    Compress4To1,
}

fn process(chain: Chain, x: f64) -> f64 {
    match chain {
        Chain::Identity => x,
        Chain::GainHalf => 0.5 * x,
        Chain::Tanh2 => (2. * x).tanh() / 2_f64.tanh(),
        Chain::Compress4To1 => {
            let knee = 10_f64.powf(-18. / 20.);
            let v = x.abs();
            if v <= knee {
                x
            } else {
                x.signum() * knee * (v / knee).powf(0.25)
            }
        }
    }
}

fn fundamental(samples: &[f64], phase: &[f64]) -> f64 {
    let (mut s, mut c) = (0., 0.);
    for (x, p) in samples.iter().zip(phase) {
        s += x * p.sin();
        c += x * p.cos();
    }
    s.hypot(c)
}

#[test]
#[ignore = "needs N1849_CASE_DIR"]
fn n1849_independent_gain_static_coherent_fixture() {
    let mut rows = 0usize;
    for rate in [44_100u32, 48_000, 96_000] {
        for hz in [100usize, 1_000, 5_000] {
            for level_db in [-30_f64, -18., -6.] {
                for chain in [
                    Chain::Identity,
                    Chain::GainHalf,
                    Chain::Tanh2,
                    Chain::Compress4To1,
                ] {
                    let frames = rate as usize;
                    let phase: Vec<f64> = (0..frames)
                        .map(|n| 2. * PI * ((n * hz) % frames) as f64 / frames as f64)
                        .collect();
                    let amplitude = 10_f64.powf(level_db / 20.);
                    let dry: Vec<f64> = phase.iter().map(|p| amplitude * p.sin()).collect();
                    let pre: Vec<f64> = dry.iter().map(|&x| f64::from(x as f32)).collect();
                    let post: Vec<f64> = dry
                        .iter()
                        .map(|&x| f64::from(process(chain, x) as f32))
                        .collect();
                    let expected =
                        20. * (fundamental(&post, &phase) / fundamental(&pre, &phase)).log10();
                    let q = analyze_coherent_tone(&pre, &post, None, f64::from(rate), hz)
                        .expect("coherent fixture expected readable");
                    let actual = q.post_fundamental_dbfs - q.pre_fundamental_dbfs;
                    let case = format!("{rate} Hz={hz} {level_db} dB {chain:?}");
                    assert!(
                        (actual - expected).abs() <= 0.05,
                        "{case}: actual {actual} expected {expected}"
                    );
                    // 答えが式で分かる 2 つは、射影の計算とも別に確かめる。
                    match chain {
                        Chain::Identity => assert!(actual.abs() <= 0.05, "{case}: {actual}"),
                        Chain::GainHalf => assert!(
                            (actual - 20. * 0.5_f64.log10()).abs() <= 0.05,
                            "{case}: {actual}"
                        ),
                        _ => {}
                    }
                    rows += 1;
                }
            }
        }
    }
    assert_eq!(rows, 108);
}
