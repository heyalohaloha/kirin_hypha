use super::*;

const RATES: [u32; 6] = [44_100, 48_000, 88_200, 96_000, 176_400, 192_000];

/// A 1 kHz tone at -6 dBFS whose gain moves from 1 to 0.5 with time constant tau.
fn step(rate: u32, tau_ms: f64) -> (Vec<f32>, Vec<f32>) {
    let lead = f64::from(aperture(rate).unwrap() as u32);
    let pre: Vec<f32> = (0..rate * 2)
        .map(|i| {
            (0.5 * (std::f64::consts::TAU * 1000. * f64::from(i) / f64::from(rate)).sin()) as f32
        })
        .collect();
    let post = pre
        .iter()
        .enumerate()
        .map(|(i, x)| {
            let t = (i as f64 - lead).max(0.) * 1000. / f64::from(rate);
            (f64::from(*x) * (0.5 + 0.5 * (-t / tau_ms).exp())) as f32
        })
        .collect();
    (pre, post)
}

fn read(rate: u32, tau_ms: f64) -> [Time; 2] {
    let (pre, post) = step(rate, tau_ms);
    let (a, b) = (
        amplitude(&pre, rate).unwrap(),
        amplitude(&post, rate).unwrap(),
    );
    let gain: Vec<f32> = a.iter().zip(&b).map(|(x, y)| (y / x) as f32).collect();
    times(&gain, 1., 0.5, rate, 0.).unwrap()
}

/// Audit ㉔: the window was 10 ms at 44.1 kHz and 1 ms at 48 kHz.
#[test]
fn the_window_is_one_millisecond_at_every_rate() {
    for rate in RATES {
        let samples = aperture(rate).unwrap() as f64;
        assert!((samples - f64::from(rate) / 1000.).abs() <= 0.5, "{rate}");
    }
}

/// 6 rates, 7 time constants. Above the window the true value is read within
/// 10 % or 0.2 ms; at or below it only the limit is given, and it holds.
#[test]
fn known_time_constants_are_read_at_every_rate() {
    println!("TIMING\trate\ttau_ms\ttrue63\tread63\ttrue1090\tread1090");
    for rate in RATES {
        for tau in [0.1, 0.3, 1., 3., 10., 30., 100.] {
            let [a, b] = read(rate, tau);
            let truth = [tau * -(0.37_f64.ln()), tau * 9_f64.ln()];
            let shown = |t: Time| {
                if t.below {
                    format!("<={:.3}", t.last_ms)
                } else {
                    format!("{:.3}", t.first_ms)
                }
            };
            println!(
                "TIMING\t{rate}\t{tau}\t{:.3}\t{}\t{:.3}\t{}",
                truth[0],
                shown(a),
                truth[1],
                shown(b)
            );
            for (t, truth) in [a, b].into_iter().zip(truth) {
                if t.below {
                    assert!(truth <= t.last_ms, "{rate} {tau}: {truth} > {t:?}");
                } else {
                    let limit = (0.1 * truth).max(0.2);
                    assert!(
                        (t.first_ms - truth).abs() <= limit,
                        "{rate} {tau}: {truth} {t:?}"
                    );
                }
            }
            assert!(tau < 3. || (!a.below && !b.below), "{rate} {tau}");
            assert!(tau > 0.3 || (a.below && b.below), "{rate} {tau}");
        }
    }
}

#[test]
fn a_gain_that_comes_back_gives_a_range_and_one_that_never_arrives_gives_nothing() {
    let rate = 48_000;
    // One window (48 samples) before the step, then the trace.
    let gain: Vec<f32> = (0..48_000)
        .map(|i| match i {
            0..480 => 1.,
            480..960 => 0.55,
            960..1440 => 0.9,
            _ => 0.5,
        })
        .collect();
    let [t63, _] = times(&gain, 1., 0.5, rate, 0.).unwrap();
    assert!(!t63.below && t63.first_ms < 11. && t63.last_ms > 29.);
    assert!(times(&[1.; 4800], 1., 0.5, rate, 0.).is_none());
}

/// Truth of the synthetic compressor: 63 % and 10-90 % times of its own gain.
fn own_times(gain: &[f64], rate: u32) -> [f64; 2] {
    let (from, to) = (gain[0], gain[gain.len() - 1]);
    let at = |level: f64| {
        let i = gain.iter().position(|g| (g - from) / (to - from) >= level);
        i.unwrap() as f64 * 1000. / f64::from(rate)
    };
    [at(0.63), at(0.9) - at(0.1)]
}

/// -30 to -6 dBFS and back through a 4:1 compressor at -18 dBFS whose detector
/// moves in decibels, so the gain trace is not one exponential.
#[test]
fn a_synthetic_compressor_is_read_as_its_own_gain_moves() {
    println!("COMP\trate\tattack\trelease\tdirection\ttrue63\tread63\ttrue1090\tread1090");
    for rate in [44_100, 48_000, 96_000] {
        for (attack, release) in [(0.1, 20.), (1., 50.), (10., 100.), (30., 300.)] {
            for (direction, from, to, tau) in [
                ("attack", -30.0_f64, -6.0_f64, attack),
                ("release", -6., -30., release),
            ] {
                let reduction = |level: f64| -0.75 * (level + 18.).max(0.);
                let keep = (-1000. / (tau * f64::from(rate))).exp();
                let mut level = from;
                let (mut pre, mut post, mut gain) = (vec![], vec![], vec![]);
                let lead = aperture(rate).unwrap() as u32;
                for i in 0..rate * 2 + lead {
                    if i >= lead {
                        level = to + (level - to) * keep;
                    }
                    let tone =
                        (std::f64::consts::TAU * 1000. * f64::from(i) / f64::from(rate)).sin();
                    let x = 10_f64.powf(to / 20.) * tone;
                    let g = 10_f64.powf(reduction(level) / 20.);
                    pre.push(x as f32);
                    post.push((x * g) as f32);
                    gain.push(g);
                }
                let truth = own_times(&gain[lead as usize..], rate);
                gain.clear();
                let initial = 10_f64.powf(reduction(from) / 20.);
                let settled = 10_f64.powf(reduction(to) / 20.);
                let (a, b) = (
                    amplitude(&pre, rate).unwrap(),
                    amplitude(&post, rate).unwrap(),
                );
                let trace: Vec<f32> = a.iter().zip(&b).map(|(x, y)| (y / x) as f32).collect();
                let read = times(&trace, initial, settled, rate, 0.).unwrap();
                let shown = |t: Time| {
                    if t.below {
                        format!("<={:.3}", t.last_ms)
                    } else {
                        format!("{:.3}", t.first_ms)
                    }
                };
                println!(
                    "COMP\t{rate}\t{attack}\t{release}\t{direction}\t{:.3}\t{}\t{:.3}\t{}",
                    truth[0],
                    shown(read[0]),
                    truth[1],
                    shown(read[1])
                );
                for (t, truth) in read.into_iter().zip(truth) {
                    if t.below {
                        assert!(
                            truth <= t.last_ms,
                            "{rate} {direction} {tau}: {truth} {t:?}"
                        );
                    } else {
                        let limit = (0.1 * truth).max(0.5);
                        assert!(
                            (t.first_ms - truth).abs() <= limit,
                            "{rate} {direction} {tau}: {truth} {t:?}"
                        );
                    }
                }
            }
        }
    }
}

/// N1836 supervisor 0100: instantaneous memoryless gain change is never a
/// longer numerical transition. Use actual envelope width, six rates.
#[test]
fn n1836_instantaneous_gain_has_only_aperture_upper_bound() {
    for rate in RATES {
        let width = aperture(rate).unwrap();
        let bound = width as f64 * 1000. / rate as f64;
        for (initial, final_gain) in [(1., 0.5), (0.5, 1.), (1., 1.25), (1.25, 1.)] {
            let pre: Vec<f32> = (0..width * 8)
                .map(|i| {
                    (0.2 * (std::f64::consts::TAU * 1000. * i as f64 / rate as f64).sin()) as f32
                })
                .collect();
            let post: Vec<f32> = pre
                .iter()
                .enumerate()
                .map(|(i, x)| (f64::from(*x) * if i < width { initial } else { final_gain }) as f32)
                .collect();
            let a = amplitude(&pre, rate).unwrap();
            let b = amplitude(&post, rate).unwrap();
            let gain: Vec<f32> = a.iter().zip(b).map(|(x, y)| (y / x) as f32).collect();
            if let Some(readings) = times(&gain, initial, final_gain, rate, 0.) {
                for t in readings {
                    assert!(
                        t.below && t.last_ms <= bound + 1e-9,
                        "{rate}: {t:?} > {bound}"
                    );
                }
            }
        }
    }
}

/// Numbers audit 1, counter-example 24: gain 1 to 0.5 with 10 ms. 63 % is
/// reached at 9.94 ms and 10-90 % takes 21.97 ms; at 44.1 kHz the old 10 ms
/// window gave no number.
#[test]
fn numbers1_counter_24_ten_millisecond_step_is_read_at_every_rate() {
    for rate in RATES {
        let [a, b] = read(rate, 10.);
        let truth = [-10. * 0.37_f64.ln(), 10. * 9_f64.ln()];
        for (name, t, truth) in [("t63_ms", a, truth[0]), ("t10_90_ms", b, truth[1])] {
            println!(
                "NUM1\t24\t{rate}\t{name}\t{:.3}\ttruth {truth:.3}\tdiff {:.3}",
                t.first_ms,
                t.first_ms - truth
            );
            assert!(!t.below && (t.first_ms - truth).abs() <= 0.1 * truth);
        }
    }
}
