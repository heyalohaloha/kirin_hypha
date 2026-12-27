//! "No change" is an answer only when the gain really does not move.
use super::*;
use std::f64::consts::TAU;

#[test]
fn plain_paths_read_no_change_and_a_compressor_does_not() {
    for rate in [44_100_u32, 48_000, 88_200, 96_000, 176_400, 192_000] {
        let (source, cuts) = stimulus(rate).unwrap();
        let mut state = 0x2545_f491_u64;
        let mut next = || {
            state ^= state << 13;
            state ^= state >> 7;
            state ^= state << 17;
            ((state >> 11) as f64 + 0.5) / (1_u64 << 53) as f64
        };
        let noisy: Vec<f32> = source
            .iter()
            .map(|&v| {
                let (a, b) = (next(), next());
                v + (0.001 * (-2. * a.ln()).sqrt() * (TAU * b).cos()) as f32
            })
            .collect();
        let gain: Vec<f32> = source.iter().map(|v| v * 0.501_187).collect();
        for (name, post) in [("none", &source), ("gain", &gain), ("noise", &noisy)] {
            let change = unchanged_db(&source, post, rate, cuts)
                .unwrap_or_else(|| panic!("{rate} {name}: not read"));
            println!("{rate} level change {name} {change:.4} dB");
            assert!(change.abs() < 0.02, "{rate} {name} {change}");
        }
        // 4:1 above -24 dBFS, attack 10 ms, release 100 ms.
        let k = |seconds: f64| (-1. / (seconds * f64::from(rate))).exp();
        let (attack, release) = (k(0.010), k(0.100));
        let mut level = 0.0_f64;
        let compressed: Vec<f32> = source
            .iter()
            .map(|&v| {
                let a = f64::from(v).abs();
                level = a + (if a > level { attack } else { release }) * (level - a);
                let over = 20. * level.max(1e-9).log10() + 24.;
                (f64::from(v) * 10_f64.powf(-over.max(0.) * 0.75 / 20.)) as f32
            })
            .collect();
        assert_eq!(
            unchanged_db(&source, &compressed, rate, cuts),
            None,
            "{rate}"
        );
        let found = level_change_db(&source, &compressed, rate, cuts[0]).unwrap();
        println!("{rate} level change compressed {found:.2} dB");
        assert!(found < -10., "{rate} {found}");
    }
}

/// A very gentle compressor moves the gain by less than 0.1 dB. That is still a
/// change: only within 0.05 dB may it be called none.
#[test]
fn a_change_of_less_than_a_tenth_of_a_db_is_not_called_none() {
    for rate in [44_100_u32, 48_000, 88_200, 96_000, 176_400, 192_000] {
        let (source, cuts) = stimulus(rate).unwrap();
        // Full reduction at the high level (-6 dBFS), none at -30 dBFS.
        for reduction in [0.06_f64, 0.08, 0.10] {
            let k = |seconds: f64| (-1. / (seconds * f64::from(rate))).exp();
            let (attack, release) = (k(0.010), k(0.100));
            let mut level = 0.0_f64;
            let post: Vec<f32> = source
                .iter()
                .map(|&v| {
                    let a = f64::from(v).abs();
                    level = a + (if a > level { attack } else { release }) * (level - a);
                    // 0 below -24 dBFS, the whole reduction from -9 dBFS up.
                    let part = ((20. * level.max(1e-9).log10() + 24.) / 15.).clamp(0., 1.);
                    (f64::from(v) * 10_f64.powf(-part * reduction / 20.)) as f32
                })
                .collect();
            let found = level_change_db(&source, &post, rate, cuts[0]).unwrap();
            println!("{rate} change of {reduction} dB read {found:.4}");
            assert!(
                (found + reduction).abs() < 0.008,
                "{rate} {reduction} {found}"
            );
            assert_eq!(unchanged_db(&source, &post, rate, cuts), None, "{rate}");
        }
    }
}
