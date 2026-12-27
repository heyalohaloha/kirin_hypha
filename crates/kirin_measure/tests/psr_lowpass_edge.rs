//! Above 48 kHz LUFS-S is read 1.5 ms late (BS.1770-6 low-pass), and the True Peak side of PSR is
//! delayed by the same number of frames. One loud frame is moved across both edges of the 3 s
//! window; the expected PSR comes from a separate Python calculation of S (K weighting and
//! low-pass from the formulas) and of the True Peak over input (end - 3 s - delay, end - delay].
use kirin_measure::{
    channel_layout::{ChannelLayout, LayoutId},
    engine::MeasureEngine,
};

/// Rows are rate, frame of the loud sample, PSR at 4 s.
fn psr_at_four_seconds(rate: u32, loud: usize) -> f64 {
    let mut engine = MeasureEngine::new(rate, ChannelLayout::by_id(LayoutId::Stereo)).unwrap();
    let hop = rate as usize / 10;
    let mut psr = None;
    for block in 0..40 {
        let pcm: Vec<f64> = (block * hop..(block + 1) * hop)
            .flat_map(|i| {
                let phase = 2.0 * std::f64::consts::PI * 1_000.0 * (i as f64 / f64::from(rate));
                let base = f64::from((0.05 * (phase + std::f64::consts::FRAC_PI_4).sin()) as f32);
                let v = if i == loud {
                    f64::from((base + 0.9) as f32)
                } else {
                    base
                };
                [v, v]
            })
            .collect();
        psr = engine.push(&pcm).expect("one publication per 100 ms").psr;
    }
    psr.expect("a 3 s window of tone")
}

fn check(table: &str) {
    let rows: Vec<(u32, usize, f64)> = table
        .lines()
        .map(|line| {
            let mut fields = line.split('\t');
            (
                fields.next().unwrap().parse().unwrap(),
                fields.next().unwrap().parse().unwrap(),
                fields.next().unwrap().parse().unwrap(),
            )
        })
        .collect();
    assert!(!rows.is_empty());
    let threads = std::thread::available_parallelism().map_or(1, |n| n.get());
    let results: Vec<(f64, usize)> = std::thread::scope(|scope| {
        let workers: Vec<_> = rows
            .chunks(rows.len().div_ceil(threads))
            .map(|part| {
                scope.spawn(move || {
                    part.iter()
                        .fold((0.0_f64, 0), |(worst, bad), &(rate, loud, want)| {
                            let got = psr_at_four_seconds(rate, loud);
                            let off = (got - want).abs();
                            if off > 0.01 {
                                println!("PSREDGE mismatch\t{rate}\t{loud}\t{want}\t{got}");
                            }
                            (worst.max(off), bad + usize::from(off > 0.01))
                        })
                })
            })
            .collect();
        workers.into_iter().map(|w| w.join().unwrap()).collect()
    });
    let worst = results.iter().fold(0.0_f64, |m, r| m.max(r.0));
    let bad: usize = results.iter().map(|r| r.1).sum();
    println!("PSREDGE rows={} worst={worst:.6} dB over={bad}", rows.len());
    assert_eq!(bad, 0, "worst {worst} dB");
}

#[test]
fn a_loud_frame_at_the_window_edges_reads_as_the_independent_calculation() {
    check(include_str!("data/psr_lowpass_edge.tsv"));
}

/// Every frame within 5 ms of both edges at 88.2 / 96 / 176.4 / 192 kHz (table from the same
/// Python calculation, path in PSR_EDGE_TSV).
#[test]
#[ignore]
fn every_frame_within_five_ms_of_both_edges() {
    let path = std::env::var("PSR_EDGE_TSV").expect("set PSR_EDGE_TSV");
    check(&std::fs::read_to_string(path).unwrap());
}
