use super::*;
use kirin_measure::measure_offline::harmonics::{Harmonics, Level};

fn take(thd_db: Level) -> Harmonics {
    Harmonics {
        fundamental_hz: 1000.,
        pre_fundamental_dbfs: -15.,
        post_fundamental_dbfs: -15.,
        harmonics: Vec::new(),
        thd_db,
        thdn_db: Level::OutOfRange,
        noise_floor_dbfs: None,
        band_low_hz: 20.,
        band_high_hz: 20_000.,
        thd_limit_db: None,
        thdn_limit_db: None,
        temporal: None,
        temporal_failure: 0,
        thdn_sigma_db: None,
        thdn_windows: None,
        harmonic_sigma_db: Vec::new(),
        harmonic_windows: Vec::new(),
    }
}

/// Two takes saw about 1 %, one saw nothing: a varying reading with the range
/// of what was seen, not silence and not a missing item.
#[test]
fn a_take_below_the_floor_beside_two_readings_varies() {
    let data = [
        take(Level::ObservedDb(-40.)),
        take(Level::BelowFloor),
        take(Level::ObservedDb(-40.01)),
    ];
    let mut out = ResultPoint::default();
    assert!(pack(&mut out, &data, 29).is_some());
    assert_eq!(out.qualifier, 2);
    assert_eq!((out.low, out.value, out.high), (-40.01, -40., -40.));
}
