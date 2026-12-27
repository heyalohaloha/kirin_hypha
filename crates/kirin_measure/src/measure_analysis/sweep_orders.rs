//! Whether every in-band order of all three takes stayed below the floor.
use super::{Level, FREQ, MAX_ORDER};

pub(super) type OrderRow = [Option<Level>; 4];

/// `resolved` says whether an order can be read at an output frequency at all.
/// A point that could be read but was held back (another order or too short a
/// window could explain it) is unknown, not below the floor.
pub(super) fn all_orders_below_floor(
    takes: [&[OrderRow]; 3],
    fs: f64,
    limit: f64,
    resolved: impl Fn(usize, f64) -> bool,
) -> bool {
    if !fs.is_finite()
        || !limit.is_finite()
        || fs <= 0.
        || limit <= 0.
        || takes.iter().any(|t| t.len() != FREQ.len())
    {
        return false;
    }
    let mut saw_order = false;
    for (i, hz) in FREQ.into_iter().enumerate() {
        for k in 2..=MAX_ORDER {
            let output_hz = hz * k as f64;
            // Same numerical support as sections(). An absent, in-band
            // carrier or order is unknown, not below the floor.
            if output_hz >= fs * 0.5 || !resolved(k, output_hz) {
                continue;
            }
            if !takes.iter().all(|t| t[i][k - 2] == Some(Level::BelowFloor)) {
                return false;
            }
            saw_order = true;
        }
    }
    saw_order
}

#[cfg(test)]
#[test]
fn all_orders_below_floor_requires_every_in_band_raw_take() {
    use crate::measure_probe_signal::RESPONSE_SWEEP_RATE_FRACTION;
    let fs = 48_000.;
    let limit = fs * RESPONSE_SWEEP_RATE_FRACTION;
    let top = super::leakage::top_hz(fs, limit);
    let ok = |_: usize, output: f64| output < top;
    let good = FREQ.map(|hz| {
        std::array::from_fn(|i| (hz * ((i + 2) as f64) < 0.96 * limit).then_some(Level::BelowFloor))
    });
    assert!(all_orders_below_floor([&good; 3], fs, limit, ok));
    let mut unsupported = good;
    unsupported[0][0] = None;
    assert!(!all_orders_below_floor(
        [&good, &unsupported, &good],
        fs,
        limit,
        ok
    ));
    unsupported[0][0] = Some(Level::ObservedDb(-86.));
    assert!(!all_orders_below_floor(
        [&good, &unsupported, &good],
        fs,
        limit,
        ok
    ));
    unsupported[0][0] = Some(Level::OutOfRange);
    assert!(!all_orders_below_floor(
        [&good, &unsupported, &good],
        fs,
        limit,
        ok
    ));
    assert!(!all_orders_below_floor([&good; 3], fs, 1., |_, _| false));
    assert!(!all_orders_below_floor(
        [&good[..30], &good, &good],
        fs,
        limit,
        ok
    ));
}
