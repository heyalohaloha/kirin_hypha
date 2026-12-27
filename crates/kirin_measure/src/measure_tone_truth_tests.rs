//! The steady tones as they are played (with the synchronization mark), sent
//! through paths with known answers and read with the functions the product uses.
use crate::measure_auto_inventory::session::{Cell, Family};
use crate::measure_offline::aliasing::analyze_folds_above_pre;
use crate::measure_offline::harmonics::{analyze_captured_tone as analyze_tone, Level};
use crate::measure_offline::intermodulation::{analyze_imd_above_pre, ImdRecipe};
use crate::measure_probe_signal::program::{fold_margin, resolve_cell, StimulusProgram};
use std::num::NonZeroU64;
use std::ops::Range;

#[path = "measure_tone_truth_paths.rs"]
mod paths;
use paths::Clean;

const RATES: [u32; 6] = [44_100, 48_000, 88_200, 96_000, 176_400, 192_000];
const TONES: [Cell; 9] = [
    Cell::Gain(14, -2400),
    Cell::Gain(14, 0),
    Cell::Gain(34, -2400),
    Cell::Gain(34, 0),
    Cell::Gain(52, -2400),
    Cell::Gain(52, 0),
    Cell::Single(Family::Harmonics18),
    Cell::Single(Family::Harmonics6),
    Cell::Single(Family::Thdn),
];

struct Stimulus {
    program: StimulusProgram,
    hz: f64,
    peak: f64,
}
fn stimulus(cell: Cell, rate: u32) -> Stimulus {
    let resolved = resolve_cell(cell, rate, NonZeroU64::MIN, 1, 0.0).unwrap();
    let hz = resolved.recipe.actual_hz;
    let peak = 10f64.powf(f64::from(resolved.recipe.level_cdbfs) / 2000.0);
    let synced = resolved.with_sync(rate, 0.0).unwrap();
    Stimulus {
        program: synced.program,
        hz,
        peak,
    }
}
fn cut(samples: &[f32], windows: &[Range<usize>], lag: usize) -> Vec<f64> {
    windows
        .iter()
        .flat_map(|w| &samples[w.start + lag..w.end + lag])
        .map(|&v| f64::from(v))
        .collect()
}
/// The analysed stretch: everything after the synchronization mark.
fn windows(s: &Stimulus) -> [Range<usize>; 1] {
    let table = s.program.table();
    std::array::from_fn(|_| table.sync_frames()..table.samples().len())
}

/// The reading of one cell: distortion total in dB, or a limit.
fn read(cell: Cell, s: &Stimulus, rate: u32, post: &[f32], lag: usize) -> Level {
    let w = windows(s);
    let table = s.program.table().samples();
    let (pre, post) = (cut(table, &w, 0), cut(post, &w, lag));
    let fs = f64::from(rate);
    let n = pre.len();
    let bin = |hz: f64| (hz * n as f64 / fs).round() as usize;
    match cell {
        Cell::Single(Family::Smpte) => {
            analyze_imd_above_pre(&pre, &post, fs, [bin(60.), bin(7000.)], ImdRecipe::Smpte)
                .unwrap()
                .total_db
        }
        Cell::Single(Family::TwinTone) => {
            analyze_imd_above_pre(
                &pre,
                &post,
                fs,
                [bin(19000.), bin(20000.)],
                ImdRecipe::Difference,
            )
            .unwrap()
            .total_db
        }
        Cell::Single(Family::Alias) => {
            let mut worst = Level::BelowFloor;
            for i in 0..fold_margin::DWELLS {
                let range = fold_margin::read_window(rate, i).unwrap();
                let (pre, post) = (&pre[range.clone()], &post[range]);
                let k = fold_bin(pre);
                let total = analyze_folds_above_pre(pre, post, fs, k, 64)
                    .unwrap()
                    .candidate_total_db;
                if let Level::ObservedDb(v) = total {
                    if !matches!(worst, Level::ObservedDb(w) if w >= v) {
                        worst = total;
                    }
                }
            }
            worst
        }
        _ => {
            analyze_tone(&pre, &post, None, fs, bin(s.hz))
                .unwrap()
                .thd_db
        }
    }
}
fn fold_bin(pre: &[f64]) -> usize {
    pre.iter()
        .zip(pre.iter().cycle().skip(1))
        .filter(|&(u, v)| *u <= 0. && *v > 0.)
        .count()
}

fn every_tone() -> impl Iterator<Item = Cell> {
    TONES.into_iter().chain([
        Cell::Single(Family::Smpte),
        Cell::Single(Family::TwinTone),
        Cell::Single(Family::Alias),
    ])
}

#[test]
fn paths_that_add_nothing_never_show_a_distortion_value() {
    // Paths whose answer does not depend on how the tone starts.
    let paths = [
        Clean::Nothing,
        Clean::Gain,
        Clean::Delay,
        Clean::Dither,
        Clean::Hum,
    ];
    let mut wrong = Vec::new();
    for rate in RATES {
        for cell in every_tone() {
            let s = stimulus(cell, rate);
            for (seed, path) in paths.into_iter().enumerate() {
                let back = path.apply(s.program.table().samples(), rate, seed as u64 + 7);
                let got = read(cell, &s, rate, &back.samples, back.lag);
                if matches!(got, Level::ObservedDb(_)) {
                    wrong.push(format!("{rate}\t{cell:?}\t{path:?}\t{got:?}"));
                }
            }
        }
    }
    assert!(
        wrong.is_empty(),
        "{} false values\n{}",
        wrong.len(),
        wrong.join("\n")
    );
}

/// The plain oscillator tone of the SIGNAL screen (1 kHz at -18 dBFS), returned
/// unchanged: its own rounding lines were shown as -162 and -153 dB of THD.
#[test]
fn an_unchanged_oscillator_tone_reads_as_a_limit() {
    for rate in RATES {
        let n = 65536;
        let bin = (1000.0 * n as f64 / f64::from(rate)).round() as usize;
        let amplitude = 10f64.powf(-18.0 / 20.0);
        let tone: Vec<f64> = (0..n)
            .map(|i| {
                let turn = (bin * i % n) as f64 / n as f64;
                f64::from((amplitude * (std::f64::consts::TAU * turn).sin()) as f32)
            })
            .collect();
        let got = analyze_tone(&tone, &tone, None, f64::from(rate), bin).unwrap();
        assert_eq!(got.thd_db, Level::BelowFloor, "{rate}");
        assert_eq!(got.thdn_db, Level::BelowFloor, "{rate}");
        let limit = got.thd_limit_db.unwrap();
        println!("LIMIT\t{rate}\t{limit:.2}");
        assert!(limit < -120.0, "{rate} {limit}");
    }
}

/// Second and third order added by a memoryless curve, at a stated dBc.
fn curve(sent: &[f32], c2: f64, c3: f64) -> Vec<f32> {
    let mut y: Vec<f32> = sent
        .iter()
        .map(|&v| {
            let x = f64::from(v);
            (x + c2 * x * x + c3 * x * x * x) as f32
        })
        .collect();
    y.resize(sent.len() + 4096, 0.0);
    y
}
/// Written before measuring.
fn tolerance(dbc: f64) -> f64 {
    if dbc > -100.0 {
        0.05
    } else {
        0.2
    }
}

#[test]
fn real_second_and_third_harmonics_are_read_at_their_true_size() {
    let mut wrong = Vec::new();
    for rate in RATES {
        for cell in TONES {
            let s = stimulus(cell, rate);
            let a = s.peak;
            for dbc in [-40.0, -80.0, -110.0] {
                let r = 10f64.powf(dbc / 20.0);
                let back = curve(s.program.table().samples(), 2.0 * r / a, 4.0 * r / (a * a));
                let second = (2.0 * s.hz <= 20_000.0) as u8 as f64;
                let third = (3.0 * s.hz <= 20_000.0) as u8 as f64;
                if second + third == 0.0 {
                    continue;
                }
                // The cubic term also adds 3 r to the fundamental itself.
                let truth = 20.0 * (r * (second + third).sqrt() / (1.0 + 3.0 * r)).log10();
                match read(cell, &s, rate, &back, 0) {
                    Level::ObservedDb(db) if (db - truth).abs() <= tolerance(dbc) => {
                        println!("TRUTH\tTHD\t{rate}\t{cell:?}\t{dbc}\t{truth:.4}\t{db:.4}");
                    }
                    got => wrong.push(format!("{rate}\t{cell:?}\t{dbc}\t{truth:.3}\t{got:?}")),
                }
            }
        }
    }
    assert!(
        wrong.is_empty(),
        "{} wrong\n{}",
        wrong.len(),
        wrong.join("\n")
    );
}

/// The sixteen folding tones as they are played, at every rate.
#[test]
fn every_folding_tone_can_be_told_apart_at_every_rate() {
    for rate in RATES {
        let s = stimulus(Cell::Single(Family::Alias), rate);
        let table = s.program.table();
        let body: Vec<f64> = table.samples()[table.sync_frames()..]
            .iter()
            .map(|&v| f64::from(v))
            .collect();
        assert_eq!(
            body.len(),
            fold_margin::DWELLS * fold_margin::dwell_frames(rate).unwrap(),
            "{rate}"
        );
        let mut previous = 0;
        for i in 0..fold_margin::DWELLS {
            let tone = &body[fold_margin::read_window(rate, i).unwrap()];
            let k = fold_bin(tone);
            assert!(k > previous && 2 * k < 8192, "{rate} {k}");
            assert!(f64::from(rate) * k as f64 / 8192.0 >= 1000.0, "{rate} {k}");
            previous = k;
            let folded = |h: usize| {
                let a = h * k % 8192;
                a.min(8192 - a)
            };
            // At least one order folds onto a place of its own.
            let own = (2..=64).filter(|&h| {
                let at = folded(h);
                2 * h * k > 8192
                    && at != 0
                    && at != 4096
                    && (1..=64).all(|other| other == h || folded(other) != at)
            });
            assert!(own.count() > 0, "{rate} {k}");
        }
    }
}

/// Second and third order folding back, from the same memoryless curve.
#[test]
fn folded_second_and_third_harmonics_are_read_at_their_true_size() {
    let mut wrong = Vec::new();
    for rate in RATES {
        let s = stimulus(Cell::Single(Family::Alias), rate);
        let a = s.peak;
        for dbc in [-40.0, -80.0] {
            let r = 10f64.powf(dbc / 20.0);
            let back = curve(s.program.table().samples(), 2.0 * r / a, 4.0 * r / (a * a));
            let [w] = windows(&s);
            let pre = cut(s.program.table().samples(), std::slice::from_ref(&w), 0);
            let post = cut(&back, std::slice::from_ref(&w), 0);
            for i in 0..fold_margin::DWELLS {
                let range = fold_margin::read_window(rate, i).unwrap();
                let (pre, post) = (&pre[range.clone()], &post[range]);
                let k = fold_bin(pre);
                let folded = |h: usize| {
                    let at = h * k % 8192;
                    at.min(8192 - at)
                };
                let orders = [2, 3]
                    .into_iter()
                    .filter(|&h| {
                        let at = folded(h);
                        2 * h * k > 8192
                            && at != 0
                            && at != 4096
                            && (1..=64).all(|o| o == h || folded(o) != at)
                    })
                    .count();
                if orders == 0 {
                    continue;
                }
                let truth = 20.0 * (orders as f64 * r / (1.0 + 3.0 * r)).log10();
                let got = analyze_folds_above_pre(pre, post, f64::from(rate), k, 64)
                    .unwrap()
                    .candidate_total_db;
                match got {
                    Level::ObservedDb(db) if (db - truth).abs() <= tolerance(dbc) => {
                        println!("TRUTH\tFOLD\t{rate}\t{k}\t{dbc}\t{truth:.4}\t{db:.4}");
                    }
                    got => wrong.push(format!("{rate}\t{k}\t{dbc}\t{truth:.3}\t{got:?}")),
                }
            }
        }
    }
    assert!(
        wrong.is_empty(),
        "{} wrong\n{}",
        wrong.len(),
        wrong.join("\n")
    );
}
