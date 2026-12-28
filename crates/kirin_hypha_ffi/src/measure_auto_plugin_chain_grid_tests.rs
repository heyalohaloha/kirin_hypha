//! The level point (QUICK item 5, 101 Hz) when its third take arrives late.
use super::*;
use crate::measure_display_ffi::signal_rt_port::trial::native::kirin_hypha_signal_trial_end_cause;
use std::{cell::RefCell, rc::Rc};

const HZ: f64 = 101.0;
/// `same_path_samples(48 kHz)` = 96 (2 ms). Three takes are one path only while
/// their spread is less than that; a single take is a changed path only past it.
const LAST_INSIDE: usize = 95;
const EDGE: usize = 96;
const BEYOND: usize = 97;

/// RBJ peaking filter: +6 dB, Q 1.4, centred so that 101 Hz sits on its skirt.
fn peaking() -> ([f64; 3], [f64; 3]) {
    let w = std::f64::consts::TAU * 160.0 / 48_000.0;
    let (a, alpha) = (10f64.powf(6.0 / 40.0), w.sin() / (2.0 * 1.4));
    (
        [1.0 + alpha * a, -2.0 * w.cos(), 1.0 - alpha * a],
        [1.0 + alpha / a, -2.0 * w.cos(), 1.0 - alpha / a],
    )
}

/// What the filter does to a steady 101 Hz tone, from its coefficients alone.
fn peaking_db() -> f64 {
    let (b, a) = peaking();
    let w = std::f64::consts::TAU * HZ / 48_000.0;
    let power = |c: [f64; 3]| {
        let re = c[0] + c[1] * w.cos() + c[2] * (2.0 * w).cos();
        let im = c[1] * w.sin() + c[2] * (2.0 * w).sin();
        re * re + im * im
    };
    10.0 * (power(b) / power(a)).log10()
}

#[derive(Clone, Copy, Debug)]
enum Route {
    Straight,
    Louder,
    Bell,
}

fn processing(route: Route) -> Chain {
    let (b, a) = peaking();
    let mut z = [[0.0f64; 2]; 2];
    Box::new(move |frame: [f32; 2]| match route {
        Route::Straight => frame,
        Route::Louder => frame.map(|x| x * 10f32.powf(6.0 / 20.0)),
        Route::Bell => std::array::from_fn(|ch| {
            let x = f64::from(frame[ch]);
            let y = (b[0] * x + z[ch][0]) / a[0];
            z[ch] = [b[1] * x - a[1] * y + z[ch][1], b[2] * x - a[2] * y];
            y as f32
        }),
    })
}

/// `end_cause::DELAY_CHANGED`: what the screen is told when the path moved.
const DELAY_CHANGED: u8 = 52;

/// (kind, value, levels) of item 5, with its third take `late` samples later.
/// Err is why AUTO ended at that take without an item.
fn item_five(route: Route, late: usize) -> Result<(u32, f64, [[f64; 5]; 3]), u8> {
    let mut daw = Daw::new();
    if stopped_pair(LOGIC_AU) {
        daw.render = 0;
    }
    let shared = Rc::new(RefCell::new(processing(route)));
    let through_it = |late: usize| -> Chain {
        let shared = shared.clone();
        let mut line = std::collections::VecDeque::from(vec![[0.0f32; 2]; late]);
        Box::new(move |frame| {
            line.push_back((shared.borrow_mut())(frame));
            line.pop_front().unwrap()
        })
    };
    daw.fx = Some(through_it(0));
    let (mut owner, mut at, _) = ladder_into_body(&mut daw, spec(LOGIC_AU), 1, None);
    let (mut previous, mut takes, mut delayed) = (0, 0, false);
    for _ in 0..80 {
        let third = previous == 4 && takes == 2;
        daw.fx = Some(through_it(if third { late } else { 0 }));
        delayed |= third;
        assert!(
            returned(&mut daw, &mut owner, &at),
            "route failed before the read"
        );
        takes += 1;
        let next = successor(&at);
        let following = next_stage(&mut owner, &next, WitnessObservation::Unobserved);
        if let Some(report) = owner.product.as_ref().unwrap().phase.report.as_ref() {
            if report.ordinal == 5 {
                assert!(delayed, "the third take of item 5 was reached");
                return Ok((report.kind, report.value, report.levels));
            }
            previous = report.ordinal;
            takes = 0;
        }
        let Some(successor) = following else {
            assert!(delayed, "AUTO ended before the third take of item 5");
            assert_eq!(previous, 4, "no item 5 was published");
            // SAFETY: the test owns this stage.
            return Err(unsafe { kirin_hypha_signal_trial_end_cause(&*owner) });
        };
        owner = successor;
        at = next;
    }
    panic!("no fifth item receipt");
}

#[test]
fn a_third_take_just_inside_the_same_path_keeps_the_true_gain() {
    let (kind, value, levels) = item_five(Route::Louder, LAST_INSIDE).expect("item 5 at 95");
    assert_eq!(kind, 11);
    assert!(levels[2][3] != 1.0 && levels[2][4] == 0.0, "{levels:?}");
    assert!((value - 6.0).abs() <= 0.05, "{value}");
}

/// At exactly 2 ms the run goes on, but the three takes are not one delay.
#[test]
fn a_third_take_at_the_edge_goes_on_without_a_number() {
    let (kind, value, _) = item_five(Route::Louder, EDGE).expect("item 5 at 2 ms");
    assert_eq!((kind, value), (UNREAD, 0.0));
}

#[test]
fn n1800_grid_third_take_one_sample_later_keeps_the_true_gain() {
    for (route, expected) in [
        (Route::Straight, 0.0),
        (Route::Louder, 6.0),
        (Route::Bell, peaking_db()),
    ] {
        let (kind, on_time, _) = item_five(route, 0).expect("item 5 on time");
        assert_eq!(kind, 11, "{route:?} on time");
        let (kind, late, levels) = item_five(route, 1).expect("item 5 one sample late");
        // Gain present and measured: the column is there (2, 3) and its state is 0 (2, 4).
        assert_eq!(kind, 11, "{route:?}");
        assert!(
            levels[2][3] != 1.0 && levels[2][4] == 0.0,
            "{route:?} {levels:?}"
        );
        assert!((late - on_time).abs() <= 0.05, "{route:?} {late} {on_time}");
        assert!(
            (late - expected).abs() <= 0.05,
            "{route:?} {late} {expected}"
        );
    }
}

/// Further than the same path (2 ms) is a changed path: the run ends there with
/// DELAY_CHANGED and no number for the item, before any three takes are compared.
#[test]
fn a_third_take_beyond_the_same_path_stops_the_run() {
    let ended = item_five(Route::Straight, BEYOND);
    assert_eq!(ended.map(|item| item.0), Err(DELAY_CHANGED));
}
