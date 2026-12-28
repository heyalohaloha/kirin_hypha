use kirin_measure::measure_offline::{
    imd_temporal::{analyze_three_with_range, ImdTemporal},
    intermodulation::ImdRecipe,
};
use std::f64::consts::{PI, TAU};
#[test]
fn n1828_twenty_hz_half_db_motion_is_not_a_settled_scalar() {
    let mut checks = 0;
    for rate in [44100, 48000, 88200, 96000, 176400, 192000] {
        for phase in 0..8 {
            for level in [-6, 0, 6] {
                let gain = 10_f64.powf(f64::from(level) / 20.);
                let lp = f64::from(phase) * PI / 4.;
                let hp = 0.13 * f64::from(phase);
                let y: Vec<_> = (0..rate)
                    .map(|i| {
                        let t = f64::from(i) / f64::from(rate);
                        let l = TAU * 60. * t + lp;
                        let h = TAU * 7000. * t + hp;
                        let d = 0.03 * 10_f64.powf(0.5 / 20. * (TAU * 20. * t + lp).sin());
                        f64::from(
                            (gain * (0.25 * l.sin() + 0.0625 * (1. + d * l.sin()) * h.sin()))
                                as f32,
                        )
                    })
                    .collect();
                let (state, _) =
                    analyze_three_with_range([&y, &y, &y], f64::from(rate), ImdRecipe::Smpte, 0.5);
                assert_eq!(
                    state,
                    ImdTemporal::Moved,
                    "rate={rate} phase={phase} level={level}"
                );
                checks += 1;
            }
        }
    }
    assert_eq!(checks, 144);
}
