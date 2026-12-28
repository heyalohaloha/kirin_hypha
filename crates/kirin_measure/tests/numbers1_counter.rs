//! Numbers audit 1, counter-example 5: the path adds a component in the
//! opposite phase of what the sent tone already carries, so both magnitudes are
//! equal. Added: 2e-5 of the reference tone, -93.98 dBc. A reading may give
//! that number, or only a limit, but the limit must not lie below it.
use kirin_measure::measure_offline::aliasing::analyze_folds_above_pre;
use kirin_measure::measure_offline::harmonics::Level;
use kirin_measure::measure_offline::intermodulation::{analyze_imd_above_pre, ImdRecipe};
use std::f64::consts::TAU;

const RATES: [u32; 6] = [44_100, 48_000, 88_200, 96_000, 176_400, 192_000];
const TRUTH_DB: f64 = -93.979_400_086_720_37;

/// One second (bin = Hz) of the given lines (Hz, amplitude), as f32 samples.
fn lines(rate: u32, parts: &[(usize, f64)]) -> Vec<f64> {
    (0..rate as usize)
        .map(|i| {
            let v: f64 = parts
                .iter()
                .map(|&(k, a)| a * (TAU * ((k * i) % rate as usize) as f64 / f64::from(rate)).sin())
                .sum();
            f64::from(v as f32)
        })
        .collect()
}

fn judge(label: &str, rate: u32, level: Level, limit: Option<f64>) -> bool {
    let (shown, ok) = match level {
        Level::ObservedDb(v) => (format!("value {v:.4}"), (v - TRUTH_DB).abs() <= 0.1),
        Level::BelowFloor => (
            format!("limit {limit:?}"),
            limit.is_some_and(|l| l >= TRUTH_DB - 0.01),
        ),
        Level::OutOfRange => ("out of range".into(), true),
    };
    println!("NUM1\t5\t{rate}\t{label}\t{shown}\ttruth {TRUTH_DB:.4}\t{ok}");
    ok
}

#[test]
fn numbers1_counter_5_opposite_phase_residual_is_not_read_as_clean() {
    let mut all = true;
    for rate in RATES {
        // SMPTE: reference is the returned 7 kHz line.
        let carriers = [(60, 0.4), (7_000, 0.1)];
        let residual = |sign: f64| {
            let mut v = carriers.to_vec();
            v.push((6_940, sign * 1e-6));
            lines(rate, &v)
        };
        let fs = f64::from(rate);
        let (pre, post) = (residual(1.0), residual(-1.0));
        let r = analyze_imd_above_pre(&pre, &post, fs, [60, 7_000], ImdRecipe::Smpte).unwrap();
        all &= judge("smpte_total", rate, r.total_db, r.limit_db);
        // TWIN: reference is the sum of the two returned lines.
        let residual =
            |sign: f64| lines(rate, &[(19_000, 0.1), (20_000, 0.1), (1_000, sign * 2e-6)]);
        let (pre, post) = (residual(1.0), residual(-1.0));
        let r = analyze_imd_above_pre(&pre, &post, fs, [19_000, 20_000], ImdRecipe::Difference)
            .unwrap();
        all &= judge("twin_total", rate, r.total_db, r.limit_db);
        // FOLD: a tone whose second harmonic folds back.
        let k = rate as usize * 3 / 10;
        let folded = rate as usize - 2 * k;
        let residual = |sign: f64| lines(rate, &[(k, 0.5), (folded, sign * 5e-6)]);
        let (pre, post) = (residual(1.0), residual(-1.0));
        let r = analyze_folds_above_pre(&pre, &post, fs, k, 64).unwrap();
        all &= judge("fold_total", rate, r.candidate_total_db, r.limit_db);
    }
    assert!(all);
}
