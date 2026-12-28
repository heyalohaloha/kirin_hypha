use super::*;
use kirin_measure::measure_offline::{
    harmonics::Repeatability,
    level_frequency::{GridKey, GridPoint, Unrested},
};

fn names(p: &ResultPoint) -> Vec<&'static str> {
    metrics(p).iter().map(|m| m.name).collect()
}

#[test]
fn harmonic_peak_when_proved_below_floor_does_not_name_an_order() {
    let mut p = ResultPoint {
        kind: 25,
        count: 3,
        ..Default::default()
    };
    assert!(metrics(&p)
        .iter()
        .all(|m| m.state == NotMeasured && m.value.is_none()));
    assert_eq!(
        metrics(&p)[0].basis,
        "no harmonic order was steady over three takes at any frequency"
    );
    p.qualifier = super::super::super::spectral::HARMONICS_BELOW_FLOOR;
    let floor = metrics(&p);
    assert_eq!(floor[0].state, BelowFloor);
    assert_eq!(floor[0].basis, "aligned");
    assert!(floor.iter().all(|m| m.value.is_none()));
    assert!(floor[1..].iter().all(|m| m.state == NotMeasured));
    p.qualifier = 3;
    p.value = -72.;
    p.measured_input = 1000.;
    assert_eq!(
        metrics(&p).iter().map(|m| m.value).collect::<Vec<_>>(),
        vec![Some(-72.), Some(3.), Some(1000.)]
    );
}

#[test]
fn a_gain_that_does_not_move_is_saved_as_a_measured_zero() {
    let p = ResultPoint {
        kind: 49,
        ..Default::default()
    };
    assert_eq!(names(&p), ["gain_change"]);
    assert_eq!(metrics(&p)[0].value, Some(0.0));
}

#[test]
fn missing_gain_takes_leave_the_unavailable_row_without_metrics() {
    for kind in [11, 12] {
        let mut p = ResultPoint {
            kind,
            ..Default::default()
        };
        for state in [2., 3., 4.] {
            p.levels[2][3] = 1.;
            p.levels[2][4] = state;
            assert!(metrics(&p).is_empty(), "kind {kind} gain state {state}");
        }
        p.levels[2] = [0.; 5];
        let full: &[&str] = if kind == 11 {
            &["gain", "input", "thd"]
        } else {
            &["gain", "input"]
        };
        assert_eq!(names(&p), full, "kind {kind} with every take");
        p.levels[2][4] = 3.;
        assert_eq!(
            names(&p),
            full,
            "kind {kind} below floor with every take keeps its row"
        );
    }
}

#[test]
fn a_step_that_ends_near_zero_is_not_filed_as_an_unstable_burst() {
    let p = |kind, qualifier| ResultPoint {
        kind,
        qualifier,
        ..Default::default()
    };
    assert_eq!(file_kind(&p(20, 2)), 50);
    for (kind, qualifier) in [(20, 0), (20, 1), (10, 2), (22, 0)] {
        assert_eq!(file_kind(&p(kind, qualifier)), kind);
    }
}

fn level_point(gain: Repeatability, unrested: Option<Unrested>) -> GridPoint {
    GridPoint {
        key: GridKey {
            bin: 1000,
            input_mdbfs: -18_000,
        },
        hz: 1000.,
        measured_pre_peak_dbfs: -18.,
        gain,
        thd: Repeatability::NotMeasured,
        thd_limit_db: None,
        unrested,
    }
}

/// A point that has a reason for not being one number carries no one number
/// into the row, and the file gives it none either.
#[test]
fn a_level_point_with_a_reason_is_never_saved_as_one_number() {
    let range = Repeatability::Varying {
        min_db: -3.2,
        max_db: -2.9,
    };
    let cases = [
        (range, Some(Unrested::StillSettling), 5., Varying, true),
        (range, Some(Unrested::Noise), 9., Varying, true),
        (
            Repeatability::NotMeasured,
            Some(Unrested::Noise),
            8.,
            NotMeasured,
            false,
        ),
        (
            Repeatability::NotMeasured,
            Some(Unrested::TooShort),
            7.,
            NotMeasured,
            false,
        ),
    ];
    for (gain, why, code, state, ranged) in cases {
        for kind in [11, 12] {
            // As the AUTO row stands before the gain is placed: the median take.
            let mut p = ResultPoint {
                kind,
                value: -3.05,
                low: -3.1,
                high: -3.0,
                ..Default::default()
            };
            p.gain(&level_point(gain, why));
            assert_eq!((p.value, p.levels[2][4]), (0., code));
            let row = metrics(&p);
            let saved = row.iter().find(|m| m.name == "gain").unwrap();
            assert_eq!((saved.state, saved.value), (state, None));
            assert_eq!(saved.range, ranged.then_some([-3.2, -2.9]));
            assert_eq!(
                (p.low, p.high),
                if ranged { (-3.2, -2.9) } else { (0., 0.) }
            );
        }
    }
    let mut steady = ResultPoint {
        kind: 11,
        ..Default::default()
    };
    steady.gain(&level_point(
        Repeatability::Measured {
            db: -3.,
            spread_db: 0.001,
        },
        None,
    ));
    let row = metrics(&steady);
    assert_eq!((steady.levels[2][4], row[0].value), (0., Some(-3.)));
}

/// A take too short to read keeps its cause in the existing basis field. The
/// same number on a distortion row is another thing and stays as it was.
#[test]
fn only_a_short_level_gain_is_saved_as_too_short() {
    for kind in [11, 12] {
        let mut p = ResultPoint {
            kind,
            ..Default::default()
        };
        p.gain(&level_point(
            Repeatability::NotMeasured,
            Some(Unrested::TooShort),
        ));
        let row = metrics(&p);
        let saved = row.iter().find(|m| m.name == "gain").unwrap();
        assert_eq!(saved.basis, "take_too_short_for_one_value");
        assert_eq!(
            serde_json::to_value(saved)
                .unwrap()
                .as_object()
                .unwrap()
                .len(),
            7,
            "existing fields only"
        );
    }
    let tone = ResultPoint {
        kind: 27,
        qualifier: 7,
        ..Default::default()
    };
    assert!(metrics(&tone)
        .iter()
        .all(|m| m.basis != "take_too_short_for_one_value"));
}

#[test]
fn n1806_no_unknown_or_invalid_noise_width_is_saved_as_gain() {
    for code in [0., 1., 2., 3., 4., 5., 8., 9., 10.] {
        let p = ResultPoint {
            kind: 11,
            low: -3.2,
            high: -2.9,
            value: -3.,
            ..Default::default()
        };
        let mut p = p;
        p.levels[2][4] = code;
        let row = metrics(&p);
        let gain = row.iter().find(|m| m.name == "gain").unwrap();
        assert_eq!(gain.value.is_some(), code == 0.);
        assert_eq!(gain.range.is_some(), matches!(code, 1. | 5. | 9.));
        if code == 9. {
            assert_eq!(gain.state, Varying);
        }
        if code == 8. || code == 10. {
            assert_eq!(gain.state, NotMeasured);
        }
    }
    for (low, high) in [
        (-3., -3.),
        (-3., -1.99),
        (f64::NAN, -3.),
        (-3., f64::INFINITY),
    ] {
        let mut p = ResultPoint {
            kind: 11,
            low,
            high,
            value: -3.,
            ..Default::default()
        };
        p.levels[2][4] = 9.;
        let row = metrics(&p);
        let gain = row.iter().find(|m| m.name == "gain").unwrap();
        assert_eq!(
            (gain.state, gain.value, gain.range),
            (NotMeasured, None, None)
        );
    }
}

#[test]
fn distortion_noise_width_is_not_a_numeric_observation() {
    for kind in [27, 28, 30, 40, 41] {
        let mut p = ResultPoint {
            kind,
            qualifier: 9,
            low: -80.123,
            high: -79.654,
            value: -80.,
            ..Default::default()
        };
        if kind >= 40 {
            p.levels[0][0] = 2.;
            p.levels[0][1] = 9.;
        }
        let m = metrics(&p);
        assert_eq!(m[0].state, Varying);
        assert_eq!(m[0].value, None);
        assert_eq!(m[0].range, Some([p.low, p.high]));
        assert!(m[0].basis.contains("noise"));
        p.low = p.high;
        let m = metrics(&p);
        assert_eq!(m[0].state, NotMeasured);
        assert_eq!(m[0].value, None);
        assert_eq!(m[0].range, None);
    }
}

#[cfg(test)]
mod static_reference_file_tests {
    use super::*;

    #[test]
    fn near_gain_and_fit_keep_distinct_reference_bases_and_a_real_tail_delta() {
        let mut p = ResultPoint {
            kind: 12,
            qualifier: 7,
            peak: 0.,
            value: -6.,
            low: -6.,
            high: -6.,
            ..Default::default()
        };
        p.levels[2][2] = 0.03;
        p.levels[1] = [-18., 4., 0., 0., 3.];
        let got = metrics(&p);
        let get = |name| got.iter().find(|m| m.name == name).unwrap();
        assert_eq!(get("gain").basis, "reference: nearly settled static gain");
        assert_eq!(get("tail_window_delta").value, Some(0.03));
        assert!(get("compressor_ratio").basis.starts_with("reference:"));
        assert!(get("compressor_threshold").basis.starts_with("reference:"));
        p.qualifier = 0;
        assert!(metrics(&p)
            .iter()
            .all(|m| m.name != "tail_window_delta" && !m.basis.starts_with("reference:")));
    }
}
#[test]
fn clip_advisory_flag_does_not_enter_saved_values_or_qualifier() {
    for kind in [14, 17] {
        for focus in 0..3 {
            let mut p = ResultPoint {
                kind,
                qualifier: focus,
                value: 0.124,
                low: 0.124,
                high: 0.124,
                ..Default::default()
            };
            let original = serde_json::to_string(&metrics(&p)).unwrap();
            p.qualifier |= 4;
            assert_eq!(saved_qualifier(&p), focus);
            assert_eq!(serde_json::to_string(&metrics(&p)).unwrap(), original);
        }
    }
}
#[test]
fn unstable_clock_sync_saves_reason_not_zero_or_range() {
    let p = ResultPoint {
        kind: 10,
        qualifier: 5,
        value: 0.,
        low: 0.,
        high: 0.,
        ..Default::default()
    };
    let rows = metrics(&p);
    assert_eq!(rows.len(), 1);
    assert_eq!(rows[0].state, DelayUnstable);
    assert!(rows[0].value.is_none() && rows[0].range.is_none() && rows[0].spread.is_none());
}

#[test]
fn n1807_reason_basis_contract_is_additive_without_new_fields() {
    // Decode the persisted token, not a new field or a guess based on Varying.
    fn read_reason(basis: &str) -> Option<u32> {
        match basis {
            "range_moved_while_recording" => Some(1),
            "range_still_settling" => Some(5),
            "noise_too_large_for_one_value" => Some(8),
            "range_noise_while_recording" => Some(9),
            _ => None,
        }
    }
    for kind in [11, 12, 27, 28, 30, 40, 41, 42] {
        for reason in [1u32, 5, 8, 9] {
            let mut p = ResultPoint {
                kind,
                value: -6.,
                low: -6.2,
                high: -5.9,
                ..Default::default()
            };
            let metric = match kind {
                11 | 12 => {
                    p.levels[2][4] = reason as f64;
                    "gain"
                }
                27 | 28 | 30 => {
                    p.qualifier = if reason == 1 { 2 } else { reason };
                    "thd"
                }
                _ => {
                    p.levels[0][0] = if reason == 8 { 0. } else { 2. };
                    p.levels[0][1] = reason as f64;
                    "excess"
                }
            };
            let metric = if kind == 30 { "thdn" } else { metric };
            let row = metrics(&p);
            let m = row.iter().find(|x| x.name == metric).unwrap();
            assert_eq!(m.value, None);
            assert_eq!(m.state, if reason == 8 { NotMeasured } else { Varying });
            assert_eq!(
                m.range,
                if reason == 8 {
                    None
                } else {
                    Some([-6.2, -5.9])
                }
            );
            let json = serde_json::to_value(m).unwrap();
            assert_eq!(json.as_object().unwrap().len(), 7, "existing fields only");
            assert_eq!(read_reason(json["basis"].as_str().unwrap()), Some(reason));
            assert!(json["value"].is_null());
            assert_eq!(json["range"].is_null(), reason == 8);
        }
    }
    for kind in 40..=42 {
        let mut p = ResultPoint {
            kind,
            ..Default::default()
        };
        p.levels[0][1] = 2.; // the total's own code for "noise keeps this from one value"
        let row = metrics(&p);
        let m = row.iter().find(|x| x.name == "excess").unwrap();
        assert_eq!((m.state, m.value, m.range), (NotMeasured, None, None));
        assert_eq!(read_reason(m.basis), Some(8));
    }
    // Old files did not distinguish moving from settling or noise.
    assert_eq!(read_reason("aligned"), None);
    assert_eq!(read_reason("reference: nearly settled static gain"), None);
    for kind in [11, 12, 27, 28, 30, 40, 41, 42] {
        let mut p = ResultPoint {
            kind,
            qualifier: 1,
            value: -6.,
            low: -6.,
            high: -6.,
            ..Default::default()
        };
        if kind >= 40 {
            p.levels[0][0] = 1.;
        }
        let row = metrics(&p);
        assert_eq!(row[0].value, Some(-6.));
        assert_eq!(read_reason(row[0].basis), None);
    }
}

#[test]
fn n1868_floor_and_upper_limit_stay_separate_and_full_precision() {
    for kind in [11, 27, 28, 30] {
        let id = if kind == 30 { "thdn" } else { "thd" };
        let key = if kind == 30 {
            "thdn_at_most"
        } else {
            "thd_at_most"
        };
        let mut p = ResultPoint {
            kind,
            qualifier: 3,
            value: -132.4512345678901,
            ..Default::default()
        };
        if kind == 11 {
            p.levels[0][0] = -132.4512345678901;
            p.value = -6.;
        }
        let rows = metrics(&p);
        let original = rows.iter().find(|m| m.name == id).unwrap();
        assert_eq!((original.state, original.value), (BelowFloor, None));
        let limit = rows.iter().find(|m| m.name == key).unwrap();
        assert_eq!((limit.state, limit.unit), (Measured, "dB"));
        assert_eq!(
            limit.value.unwrap().to_bits(),
            (-132.4512345678901_f64).to_bits()
        );
        for state in [0, 1, 2, 4, 5, 6, 7, 8] {
            p.qualifier = state;
            assert!(!metrics(&p).iter().any(|m| m.name == key));
        }
        p.qualifier = 3;
        for v in [0., f64::NAN, f64::INFINITY, f64::NEG_INFINITY] {
            p.value = v;
            p.levels[0][0] = v;
            assert!(!metrics(&p).iter().any(|m| m.name == key));
        }
    }
}

#[path = "measure_product_file_repeat_tests.rs"]
mod repeat;
