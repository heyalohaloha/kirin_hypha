//! Prints what the product engine reads for the highest GAIN tone of FULL.
//! Run by hand: `cargo test --test measure_truth_full30 -- --ignored --nocapture`.
use kirin_measure::measure_auto_inventory::session::Cell;
use kirin_measure::measure_offline::harmonics::analyze_coherent_tone;
use kirin_measure::measure_probe_signal::program::resolve_cell_for_layout;
use std::num::NonZeroU64;

#[test]
#[ignore = "prints a table for the truth sheet"]
fn full30_top_frequency() {
    for rate in [44_100_u32, 48_000, 88_200, 96_000, 176_400, 192_000] {
        for level in [-2400_i16, -1800, -1200, -600, 0] {
            // Third 29 of FULL is sixth-octave 58 from 20 Hz.
            let cell = Cell::Gain(58, level);
            let id = NonZeroU64::new(1).unwrap();
            let got = resolve_cell_for_layout(cell, rate, id, 1, 0.0, false).unwrap();
            let hz = got.recipe.actual_hz;
            let table = got.program.into_table();
            let body: Vec<f64> = table.samples().iter().map(|&v| f64::from(v)).collect();
            assert_eq!(body.len(), rate as usize);
            let read = analyze_coherent_tone(&body, &body, None, f64::from(rate), hz as usize);
            // RMS dBFS of a sine whose peak is the commanded level.
            let truth = f64::from(level) / 100. - 10. * 2_f64.log10();
            match read {
                Ok(q) => println!(
                    "ROW\t{rate}\t{}\t{hz}\t{truth:.6}\t{:.6}\t{:.6}\t{:.6}",
                    level / 100,
                    q.pre_fundamental_dbfs,
                    q.pre_fundamental_dbfs - truth,
                    q.post_fundamental_dbfs - q.pre_fundamental_dbfs
                ),
                Err(e) => println!("ROW\t{rate}\t{}\t{hz}\t{truth:.6}\t\t\t{e:?}", level / 100),
            }
        }
    }
}
