use kirin_measure::measure_offline::{
    harmonics::Level,
    imd_temporal::settled_last_read,
    intermodulation::{analyze_imd_above_pre, ImdRecipe},
};
#[test]
fn early_transient_cannot_enter_last_window_total_or_component() {
    for rate in [44100, 48000, 88200, 96000, 176400, 192000] {
        let fs = f64::from(rate);
        for (recipe, hz, side) in [
            (ImdRecipe::Smpte, [60., 7000.], 6940.),
            (ImdRecipe::Difference, [19000., 20000.], 1000.),
        ] {
            let phase = |f: f64, i: usize| std::f64::consts::TAU * f * i as f64 / fs;
            let pre: Vec<_> = (0..rate as usize)
                .map(|i| 0.2 * phase(hz[0], i).sin() + 0.2 * phase(hz[1], i).sin())
                .collect();
            let post: Vec<_> = pre
                .iter()
                .enumerate()
                .map(|(i, &x)| {
                    let amount = if i < rate as usize / 2 { 0.02 } else { 0.002 };
                    if recipe == ImdRecipe::Smpte {
                        x + amount * phase(side, i).sin() + amount * phase(7060., i).sin()
                    } else {
                        x + amount * phase(side, i).sin()
                    }
                })
                .collect();
            let full =
                analyze_imd_above_pre(&pre, &post, fs, [hz[0] as usize, hz[1] as usize], recipe)
                    .unwrap();
            let last = settled_last_read(&pre, &post, fs, recipe).unwrap();
            let expected = if recipe == ImdRecipe::Smpte {
                20. * (0.004_f64 / 0.2).log10()
            } else {
                20. * (0.002_f64 / 0.4).log10()
            };
            let Level::ObservedDb(b) = last.total_db else {
                panic!("missing {rate}: {recipe:?} last={:?}", last.total_db)
            };
            assert!(
                (b - expected).abs() < 0.05,
                "{rate} {recipe:?}: actual {b} expected {expected}"
            );
            // The whole take may refuse the step (BelowFloor, spill beside the
            // lines); when it does give a number, it must not be this one.
            match full.total_db {
                Level::ObservedDb(a) => {
                    assert!((a - b).abs() > 1., "full leaked {rate} {recipe:?}: {a} {b}")
                }
                Level::BelowFloor => (),
                other => panic!("unexpected full {rate} {recipe:?}: {other:?}"),
            }
        }
    }
}
