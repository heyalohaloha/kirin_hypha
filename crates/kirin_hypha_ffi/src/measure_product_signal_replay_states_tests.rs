//! What SIGNAL shows for PHASE, XT and the residual readings (kinds 32 to 42)
//! is what the v1 file holds and gives back. Inputs are synthetic rows.
use super::*;
use kirin_measure::measure_export::write_local_json;

const RATE: u32 = 48_000;

/// Write, read, write: the second file is the same bytes as the first.
fn round(results: Vec<Metric>) -> (MeasureDocument, String) {
    let first = through_v1(results);
    let mut bytes = Vec::new();
    write_local_json(&mut bytes, &first).unwrap();
    let second = read_local_json(bytes.as_slice()).unwrap();
    let mut again = Vec::new();
    write_local_json(&mut again, &second).unwrap();
    assert_eq!(bytes, again);
    assert_eq!(first, second);
    (second, String::from_utf8(bytes).unwrap())
}

fn saved(point: &ResultPoint) -> Option<Vec<Metric>> {
    saved_rows(
        point,
        &Reading::Sync(kirin_measure::measure_probe_delay::DelayReading {
            middle: 64.,
            low: 64.,
            high: 64.,
            two_arrivals: false,
            frequency_varying: false,
            frequency_unread: false,
            fraction_held: true,
        }),
        None,
        RATE,
        ALIGNED,
    )
}

/// One axis: every frequency has `row`, with the frequency in column 1.
fn axis(mask: u32, witnessed: bool) -> ResultPoint {
    let mut p = ResultPoint {
        kind: 32,
        count: 3,
        qualifier: 31,
        ..Default::default()
    };
    for (row, hz) in p.curve.iter_mut().zip(FREQ) {
        *row = [0.; 11];
        row[0] = f64::from(mask);
        row[1] = hz;
        row[2] = -0.5;
        row[3] = std::f64::consts::PI / 6.;
        row[4] = -60.;
        row[5] = -std::f64::consts::PI - 0.1;
        row[6] = -59.5;
        row[10] = f64::from(u8::from(witnessed));
    }
    p
}

fn first_point<'a>(doc: &'a MeasureDocument, id: &str) -> &'a PlotPoint {
    let metric = doc.results.iter().find(|m| m.id == id).unwrap();
    &metric.curve[0]
}

#[test]
fn an_axis_keeps_gain_phase_and_crosstalk() {
    let (doc, _) = round(saved(&axis(15, false)).unwrap());
    for (id, unit, value) in [
        ("direct_gain", "dB", -0.5),
        ("direct_phase", "deg", 30.),
        ("cross_gain", "dB", -60.),
        // The observed angle is kept as it is, beyond a half turn too.
        ("cross_phase", "deg", -180. - 0.1_f64.to_degrees()),
        ("xt", "dB", -59.5),
    ] {
        let metric = doc.results.iter().find(|m| m.id == id).unwrap();
        assert_eq!(metric.unit, unit, "{id}");
        assert_eq!(metric.curve.len(), FREQ.len(), "{id}");
        let point = first_point(&doc, id);
        assert_eq!(point.state, MeasureState::Measured, "{id}");
        assert!((point.value.unwrap() - value).abs() < 1e-9, "{id}");
    }
}

#[test]
fn an_unread_part_of_an_axis_has_no_number() {
    // The direct path only, at one frequency; the rest reads everything.
    let mut p = axis(15, false);
    p.curve[0][0] = 3.;
    let (doc, _) = round(saved(&p).unwrap());
    for id in ["cross_gain", "cross_phase", "xt"] {
        assert_eq!(
            first_point(&doc, id).state,
            MeasureState::NotMeasured,
            "{id}"
        );
        assert_eq!(first_point(&doc, id).value, None, "{id}");
    }
    assert_eq!(
        first_point(&doc, "direct_phase").state,
        MeasureState::Measured
    );
}

#[test]
fn a_witnessed_phase_stands_without_its_gain_and_a_cut_tail_says_so() {
    // Rows that carry the witness bits: 16 and 32 phase, 64 and 128 cut tail.
    let mut p = axis(1 | 2 | 4 | 8 | 16 | 32, true);
    p.curve[0][0] = 1. + 16. + 128.;
    let (doc, _) = round(saved(&p).unwrap());
    assert_eq!(
        first_point(&doc, "direct_phase").state,
        MeasureState::Measured
    );
    assert_eq!(
        first_point(&doc, "direct_gain").state,
        MeasureState::NotMeasured
    );
    for id in ["cross_gain", "cross_phase", "xt"] {
        assert_eq!(
            first_point(&doc, id).state,
            MeasureState::OutOfRange,
            "{id}"
        );
        assert_eq!(first_point(&doc, id).value, None, "{id}");
    }
    // With the witness marker, a gain bit alone is not a phase.
    let mut p = axis(1 | 2 | 4 | 8 | 16 | 32, true);
    p.curve[0][0] = 1. + 2.;
    let (doc, _) = round(saved(&p).unwrap());
    assert_eq!(
        first_point(&doc, "direct_phase").state,
        MeasureState::NotMeasured
    );
}

/// The 60 rows of the 32 to 35 table: four axes, five quantities, and no
/// value, one value or a range. Angles arrive in radians.
#[test]
fn every_axis_quantity_is_nothing_one_value_or_a_range() {
    let table = [
        ("direct_gain", 2, 0., [-0.25, 0.25]),
        ("direct_phase", 3, 0., [-1., 1.]),
        ("cross_gain", 4, -60., [-60.25, -59.75]),
        ("cross_phase", 5, -30., [-31., -29.]),
        ("xt", 6, -80., [-80.25, -79.75]),
    ];
    for kind in 32..=35 {
        for (k, &(id, column, one, ends)) in table.iter().enumerate() {
            let degrees = id.ends_with("phase");
            let inner = |v: f64| if degrees { v.to_radians() } else { v };
            for state in 0..3 {
                let mut p = axis(15, false);
                p.kind = kind;
                p.curve[0][column] = inner(one);
                if state != 1 {
                    // Unread here: the direct bit also carries its phase.
                    let bit = match k {
                        0 | 1 => 2,
                        2 | 3 => 4,
                        _ => 8,
                    };
                    p.curve[0][0] = f64::from(15 - bit);
                }
                if state == 2 {
                    p.curve[0][8] = f64::from(1u32 << k);
                    p.folds[2 * k][0] = inner(ends[0]) as f32;
                    p.folds[2 * k + 1][0] = inner(ends[1]) as f32;
                }
                let (doc, _) = round(saved(&p).unwrap());
                let point = first_point(&doc, id);
                let near = |a: f64, b: f64| (a - b).abs() < 1e-4;
                match state {
                    0 => {
                        assert_eq!(point.state, MeasureState::NotMeasured, "{kind} {id}");
                        assert_eq!((point.value, point.evidence), (None, None));
                    }
                    1 => {
                        assert_eq!(point.state, MeasureState::Measured, "{kind} {id}");
                        assert!(near(point.value.unwrap(), one) && point.evidence.is_none());
                    }
                    _ => {
                        assert_eq!(point.state, MeasureState::Varying, "{kind} {id}");
                        assert_eq!((point.value, point.spread), (None, None), "{kind} {id}");
                        let Some(PlotEvidence::Varying { min, max }) = point.evidence else {
                            panic!("{kind} {id}: no range")
                        };
                        assert!(near(min, ends[0]) && near(max, ends[1]), "{kind} {id}");
                    }
                }
            }
        }
    }
}

#[test]
fn an_axis_that_is_only_ranges_is_still_saved() {
    let mut p = axis(1, false);
    for (i, row) in p.curve.iter_mut().enumerate().take(FREQ.len()) {
        row[8] = 1.;
        [p.folds[0][i], p.folds[1][i]] = [-1., 1.];
    }
    let (doc, _) = round(saved(&p).unwrap());
    assert_eq!(
        first_point(&doc, "direct_gain").state,
        MeasureState::Varying
    );
    assert!(doc.results.iter().all(|m| m.id != "cross_gain"));
}

/// The synthetic rows of the 40 to 42 table: state in levels[0][0], reason in
/// levels[0][1], and one excess bin.
fn residual(kind: u32, state: u32, reason: u32) -> ResultPoint {
    let count = match kind {
        40 => 4,
        41 => 3,
        _ => 16,
    };
    let mut p = ResultPoint {
        kind,
        count: 3,
        qualifier: count,
        ..Default::default()
    };
    if state != 0 {
        [p.low, p.value, p.high] = [-40.25, -40., -39.75];
    }
    p.levels[0][0] = f64::from(state);
    p.levels[0][1] = f64::from(reason);
    for (i, row) in p.curve.iter_mut().take(count as usize).enumerate() {
        row[0] = 1_000. * (i + 1) as f64;
        row[1] = f64::from(u8::from(state != 0));
        row[2] = -40.;
    }
    p
}

#[test]
fn a_residual_is_one_value_a_range_or_nothing() {
    for kind in 40..=42 {
        let (doc, text) = round(saved(&residual(kind, 1, 0)).unwrap());
        let m = &doc.results[0];
        assert_eq!((m.id.as_str(), m.unit.as_str()), ("excess", "dBc"));
        assert_eq!(m.state, MeasureState::Measured, "{kind}");
        assert_eq!((m.value, m.evidence), (Some(-40.), None), "{kind}");
        assert!(!m.curve.is_empty() && !text.contains("\"varying\""));

        // Narrower than the old 0.1 line: the state, not the width, decides.
        let mut narrow = residual(kind, 2, 0);
        [narrow.low, narrow.value, narrow.high] = [-40.02, -40., -39.98];
        for (point, ends) in [
            (residual(kind, 2, 0), [-40.25, -39.75]),
            (narrow, [-40.02, -39.98]),
        ] {
            let (doc, _) = round(saved(&point).unwrap());
            let m = &doc.results[0];
            assert_eq!(m.state, MeasureState::Varying, "{kind}");
            assert_eq!(m.value, None, "{kind}");
            let [min, max] = ends;
            assert_eq!(
                m.evidence,
                Some(PlotEvidence::Varying { min, max }),
                "{kind}"
            );
        }

        for (reason, state) in [
            (0, MeasureState::NotMeasured),
            (1, MeasureState::BelowFloor),
            (2, MeasureState::NotMeasured),
        ] {
            let (doc, _) = round(saved(&residual(kind, 0, reason)).unwrap());
            let m = &doc.results[0];
            assert_eq!(m.state, state, "{kind} {reason}");
            assert_eq!((m.value, m.spread, m.evidence), (None, None, None));
            assert!(m.curve.is_empty(), "{kind} {reason}");
        }
    }
}

#[test]
fn a_broken_file_is_refused_and_an_earlier_one_still_reads() {
    let (_, floor) = round(saved(&residual(40, 0, 1)).unwrap());
    let number = floor.replacen("\"value\": null", "\"value\": -90.0", 1);
    assert_ne!(number, floor);
    assert!(read_local_json(number.as_bytes()).is_err());

    let (_, range) = round(saved(&residual(40, 2, 0)).unwrap());
    let reversed = range.replacen("\"min\": -40.25", "\"min\": -1.0", 1);
    assert_ne!(reversed, range);
    assert!(read_local_json(reversed.as_bytes()).is_err());
    assert!(read_local_json(&range.as_bytes()[..range.len() / 2]).is_err());

    // Before these readings a file held the two gain curves only, and a
    // residual as one value with its spread.
    let gains: Vec<Metric> = saved(&axis(15, false))
        .unwrap()
        .into_iter()
        .filter(|m| m.id.ends_with("_gain") || m.id == "direct")
        .collect();
    round(gains);
    let mut old = measured_row("excess", "dBc", -40.);
    old.spread = Some(0.05);
    round(vec![old]);
}

fn measured_row(id: &str, unit: &str, value: f64) -> Metric {
    Metric {
        id: id.into(),
        unit: unit.into(),
        value: Some(value),
        basis: ALIGNED,
        spread: None,
        state: MeasureState::Measured,
        evidence: None,
        curve: vec![],
    }
}

#[test]
fn an_unproven_fraction_is_marked_for_the_screen_and_saved_in_full() {
    let mut read = kirin_measure::measure_probe_delay::DelayReading {
        middle: 100.414,
        low: 100.414,
        high: 100.414,
        two_arrivals: false,
        frequency_varying: false,
        frequency_unread: false,
        fraction_held: false,
    };
    for held in [false, true] {
        read.fraction_held = held;
        let mut point = ResultPoint::default();
        point.sync(&read, 10).unwrap();
        assert_eq!(point.value, 100.414);
        assert_eq!(point.levels[0][1], f64::from(u8::from(!held)));
    }
}
