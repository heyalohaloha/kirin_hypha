// Diagnostic: run both the fixed baseline and candidate with identical test
// source and fixtures. Old and upstream comparison uses raw IEEE f64 bits.
use ebur128::{EbuR128, Mode};
use std::{f64::consts::PI, time::Instant};
const RATES: [u32; 8] = [8000, 16000, 44100, 48000, 88200, 96000, 176400, 192000];
const BLOCKS: [usize; 6] = [32, 64, 480, 512, 1024, 2048];
fn fixture(rate: u32, hz: f64, phase: f64, frames: usize) -> Vec<f64> {
    let amp = 10_f64.powf(-1. / 20.);
    (0..frames)
        .flat_map(|i| {
            let edge = (rate as usize / 100).max(1);
            let x = (i.min(frames - 1 - i) as f64 / edge as f64).min(1.);
            let taper = (1. - (PI * x).cos()) / 2.;
            let a = amp * taper * (2. * PI * hz * i as f64 / rate as f64 + phase).sin();
            [a, a * 0.5]
        })
        .collect()
}
fn meter(rate: u32) -> EbuR128 {
    EbuR128::new(2, rate, Mode::M | Mode::TRUE_PEAK).unwrap()
}
fn execute(m: &mut EbuR128, x: &[f64], blocks: &[usize]) -> [f64; 3] {
    let mut start = 0;
    let mut index = 0;
    while start < x.len() {
        let end = (start + blocks[index % blocks.len()] * 2).min(x.len());
        m.add_frames_f64(&x[start..end]).unwrap();
        start = end;
        index += 1;
    }
    [
        m.true_peak(0).unwrap(),
        m.true_peak(1).unwrap(),
        m.true_peak_at_cutoff().unwrap(),
    ]
}
#[test]
fn n1750_tp_rates() {
    let baseline = std::env::var_os("KIRIN_N1750_BASELINE").is_some();
    let mut failures = 0;
    for rate in RATES {
        for (label, hz, phase, minus) in [
            ("audio", 19999_f64.min(rate as f64 * 0.44), PI / 7., 0.6),
            ("quarter45", rate as f64 / 4., PI / 4., 0.2),
            (
                "device45",
                rate as f64 * 0.45,
                PI / 7.,
                if rate as f64 * 0.45 <= 20000. {
                    0.6
                } else {
                    0.7
                },
            ),
            ("above45", rate as f64 * 0.48, PI / 7., f64::INFINITY),
        ] {
            let x = fixture(rate, hz, phase, rate as usize);
            let mut m = meter(rate);
            let standard = execute(&mut m, &x, &[32]);
            let expected = -1.;
            for (idx, b) in BLOCKS.iter().enumerate() {
                // Exercise reset after unrelated loud history and alternating split.
                m.reset();
                let old = fixture(rate, 1000., 0., rate as usize / 20);
                let loud = old.iter().map(|v| v * 1.2).collect::<Vec<_>>();
                execute(&mut m, &loud, &[64]);
                m.reset();
                let same = execute(&mut m, &x, &[*b]);
                let equal = same.map(f64::to_bits) == standard.map(f64::to_bits);
                assert!(equal, "block/reset mismatch {rate} {label} {b}");
                m.reset();
                assert_eq!(
                    execute(&mut m, &x, &[*b, BLOCKS[(idx + 1) % 6]]).map(f64::to_bits),
                    standard.map(f64::to_bits)
                );
                let db = 20. * same[2].log10();
                let pass = !minus.is_finite() || (db - expected >= -minus && db - expected <= 0.2);
                println!("TPROW\t{rate}\t{label}\t{b}\t{expected}\t{db:.12}\t{minus}\t{}\t{:016x}\t{:016x}\t{:016x}",if !minus.is_finite(){"OBSERVE"}else if pass{"PASS"}else{"OUT"},same[0].to_bits(),same[1].to_bits(),same[2].to_bits());
                failures += usize::from(!pass);
            }
        }
        // Last impulse near filter tail: cutoff must include tail consistently,
        // without mutating running values or feeding padding into the meter.
        let mut tail = vec![0.; (rate as usize / 50) * 2 + 14];
        let len = tail.len();
        tail[len - 4] = 0.7;
        tail[len - 2] = -0.9;
        let mut m = meter(rate);
        let one = execute(&mut m, &tail, &[32]);
        for b in BLOCKS {
            m.reset();
            assert_eq!(
                execute(&mut m, &tail, &[b]).map(f64::to_bits),
                one.map(f64::to_bits)
            );
        }
    }
    if !baseline {
        assert_eq!(failures, 0, "TP numeric out-of-tolerance rows");
    }
}
// CPU diagnostic measures same one second stereo PCM, not generation/setup,
// on identical runner before and after. It reports raw times, not RT capacity.
#[test]
fn n1750_tp_cpu() {
    let rate = 192000;
    let x = fixture(rate, 19999., PI / 7., rate as usize);
    let mut m = meter(rate);
    for run in 0..11 {
        m.reset();
        let start = Instant::now();
        let value = execute(&mut m, &x, &[512]);
        let elapsed = start.elapsed().as_nanos();
        println!("CPUROW\t{run}\t{elapsed}\t{:016x}", value[2].to_bits());
    }
}
