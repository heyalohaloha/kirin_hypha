use super::*;

fn demo() -> Vec<Metric> {
    vec![Metric {
        name: "waveform_bias",
        unit: "FS",
        value: Some(0.05),
        spread: Some(0.),
        range: None,
        basis: "raw_post_channel_mean_at_101_hz",
        state: Measured,
    }]
}
#[test]
fn low_metrics_are_appended_only_to_the_completed_ordinary_gain_report() {
    let mut p = ResultPoint {
        kind: 11,
        hz: 101.,
        peak: -24.,
        ..Default::default()
    };
    let base = metrics(&p);
    assert_eq!(base.len(), 3);
    assert!(!base.iter().any(|m| m.name == "waveform_bias"));
    let fixed = metrics_with_auto_low(&p, demo());
    assert_eq!(fixed.first().unwrap().name, "gain");
    let row = &fixed[3];
    assert_eq!(row.name, "waveform_bias");
    assert_eq!(row.value, Some(0.05));
    assert_eq!(row.unit, "FS");

    p.levels[2][3] = 1.;
    assert!(metrics_with_auto_low(&p, demo()).is_empty());

    p.levels[2][3] = 0.;
    p.hz = 1000.;
    assert_eq!(metrics_with_auto_low(&p, demo()).len(), 3);
}

#[test]
fn a_low_take_point_saves_its_own_rows_and_an_unavailable_one_stays_empty() {
    for kind in [45, 46, 47] {
        let mut p = ResultPoint {
            kind,
            ..Default::default()
        };
        let rows = metrics_with_auto_low(&p, demo());
        assert_eq!(rows.len(), 1, "kind {kind}");
        assert_eq!(rows[0].name, "waveform_bias");
        p.qualifier = 1;
        assert!(metrics_with_auto_low(&p, demo()).is_empty(), "kind {kind}");
    }
}
