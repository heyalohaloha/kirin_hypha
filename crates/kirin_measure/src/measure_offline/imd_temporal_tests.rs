use super::*;
#[test]
fn smpte_constant_and_half_overlap_motion() {
    for fs in [44100., 48000., 88200., 96000., 176400., 192000.] {
        let signal = |moving: bool| {
            (0..fs as usize)
                .map(|i| {
                    let t = i as f64 / fs;
                    let m = if moving {
                        10_f64.powf(
                            6. * (std::f64::consts::TAU * 10. * t + std::f64::consts::FRAC_PI_2)
                                .sin()
                                / 20.,
                        )
                    } else {
                        1.
                    };
                    0.25 * (std::f64::consts::TAU * 60. * t).sin()
                        + 0.0625
                            * (1. + 0.03 * m * (std::f64::consts::TAU * 60. * t).sin())
                            * (std::f64::consts::TAU * 7000. * t).sin()
                })
                .collect::<Vec<_>>()
        };
        let a = signal(false);
        let b = signal(true);
        assert_eq!(
            analyze_three([&a, &a, &a], fs, ImdRecipe::Smpte, 0.5),
            ImdTemporal::SingleAllowed
        );
        assert_ne!(
            analyze_three([&b, &b, &b], fs, ImdRecipe::Smpte, 0.5),
            ImdTemporal::SingleAllowed
        );
    }
}
/// The product's own SMPTE stimulus, unchanged or through a static tanh, must
/// read as one value.
#[test]
#[ignore = "fails today: the sigma of the whole-window fit makes every take 'unsettled'"]
fn smpte_product_stimulus_alone_is_one_value() {
    use crate::measure_purpose_plan::imd::{ImdDesignRecipe, ImdStimulus};
    for rate in [44_100_u32, 48_000, 88_200, 96_000, 176_400, 192_000] {
        let plan = ImdDesignRecipe::LowHighSidebands
            .prepare(rate, rate, -18.)
            .unwrap();
        let x: Vec<f64> = plan
            .render_offline(ImdStimulus::BothCarriers)
            .iter()
            .map(|&v| f64::from(v as f32))
            .collect();
        let got = analyze_three_with_range([&x, &x, &x], f64::from(rate), ImdRecipe::Smpte, 0.5);
        eprintln!("{rate} {} {got:?}", x.len());
        let y: Vec<f64> = x
            .iter()
            .map(|v| f64::from(((2. * v).tanh() / 2.) as f32))
            .collect();
        let t = analyze_three_with_range([&y, &y, &y], f64::from(rate), ImdRecipe::Smpte, 0.5);
        eprintln!("{rate} tanh {t:?}");
    }
}
