// Run with --locked, --ignored --nocapture; test-support directs writes to test root.
// One portable synthetic integer PCM generator; repeat exactness is same machine only.
// Cross-machine comparison: same labels / presence, meter values 0.1 dB/LU;
// SHARP max(0.02 acum, 1%) and LRA 1 LU; CPU/clock deliberately not compared.
use kirin_measure::{
    channel_layout::{ChannelLayout, LayoutId},
    engine::MeasureEngine,
};
use std::collections::BTreeMap;

#[test]
#[ignore = "platform qualification: supervisor runs release and debug on all hosts"]
fn n1763_platform_repeat() {
    for rate in [44100_u32, 48000, 88200, 96000, 176400, 192000] {
        for pattern in 0..4_u32 {
            let mut pcm = Vec::with_capacity(rate as usize * 8);
            for i in 0..rate * 4 {
                let x = (i % 128) as i32;
                let l = match pattern {
                    0 => 0,
                    1 | 2 => (if x < 64 { x } else { 127 - x }) - 32,
                    _ => ((i.wrapping_mul(1973).wrapping_add(17) % 127) as i32) - 63,
                };
                pcm.push(f64::from(l) / 256.);
                pcm.push(f64::from(if pattern == 2 { -l } else { l }) / 256.);
            }
            for block in [32_usize, 441, 2048] {
                let mut baseline = BTreeMap::new();
                for repeat in 0..5 {
                    let mut eng =
                        MeasureEngine::new(rate, ChannelLayout::by_id(LayoutId::Stereo)).unwrap();
                    let mut result = None;
                    for part in pcm.chunks(block * 2) {
                        if let Some(r) = eng.push(part) {
                            result = Some(r)
                        }
                    }
                    let r = result.expect("4 sec fixture yields a result");
                    let s = eng.finalize();
                    for (metric, value) in [
                        ("M", r.lufs_m),
                        ("S", r.lufs_s),
                        ("I", s.lufs_i),
                        ("LRA", s.lra),
                        ("TP", r.true_peak),
                        ("TPmax", s.max_true_peak),
                        ("PSR", r.psr),
                        ("crest", r.crest),
                        ("sharp", r.sharpness),
                        ("N", r.n_prime_total),
                    ] {
                        let bit = value.map(f64::to_bits);
                        let same = if repeat == 0 {
                            baseline.insert(metric, bit);
                            true
                        } else {
                            baseline[metric] == bit
                        };
                        println!(
                            "{}\t{}\t{}\t{}\t{}\t{:?}\t{:?}\t{}",
                            rate,
                            pattern,
                            block,
                            repeat,
                            metric,
                            value,
                            bit,
                            if same { "PASS" } else { "FAIL" }
                        );
                        assert!(same, "same machine determinism: {metric}");
                    }
                }
            }
        }
    }
}
