use kirin_measure::measure_offline::distortion_settlement::{series, Nine};
fn avg(t: f64, tau: f64) -> f64 {
    if tau == 0. {
        0.
    } else {
        tau / 0.15 * ((-t / tau).exp() - (-(t + 0.15) / tau).exp())
    }
}
#[test]
fn n1828_100ms_release_6_8db_has_settled_by_last_window() {
    for sign in [-1., 1.] {
        let v = std::array::from_fn::<_, 5, _>(|i| sign * 6.8 * avg(0.15 + i as f64 * 0.15, 0.1));
        let z = [0.; 5];
        assert!(matches!(
            series([&v; 3], [&z; 3], 0.15),
            Nine::Single { .. }
        ));
    }
}
#[test]
fn n1828_fast_and_slow_tail_never_hide_a_true_five_second_change() {
    let fast = [0., 0.02, 0.05, 0.1, 0.2, 0.3];
    let slow = [0., 1., 3., 10., 30.];
    let mut rows = 0;
    for f in fast {
        for s in slow {
            if f == 0. && s == 0. {
                continue;
            }
            for amp in [0.05, 0.2, 1., 6.] {
                for sign in [-1., 1.] {
                    let truth = |t| sign * amp * (avg(t, f) + avg(t, s));
                    let v = std::array::from_fn::<_, 5, _>(|i| truth(0.15 + i as f64 * 0.15));
                    let true_difference = (truth(5.75) - truth(0.75)).abs();
                    let z = [0.; 5];
                    if true_difference > 0.25 {
                        assert!(
                            matches!(series([&v; 3], [&z; 3], 0.15), Nine::NotSettled),
                            "f={f} s={s} amp={amp} truth={true_difference}"
                        );
                    }
                    rows += 1;
                }
            }
        }
    }
    assert_eq!(rows, 232);
}
