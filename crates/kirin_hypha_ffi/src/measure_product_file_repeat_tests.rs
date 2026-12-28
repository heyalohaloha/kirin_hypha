//! 「安定せず」の入力の範囲と、SYNC の幅の保存（N1882）。

use super::*;

#[test]
fn unsettled_static_carries_only_the_observed_input_range() {
    for (kind, qualifier, low, high, expected) in [
        (18, 1, -50.25, -32.125, true),
        (18, 1, -12., -12., true),
        (18, 1, -12., -13., false),
        (18, 1, f64::NAN, -12., false),
        (18, 2, -50.25, -32.125, false),
        (18, 3, -50.25, -32.125, false),
        (31, 0, -50.25, -32.125, false),
    ] {
        let p = ResultPoint {
            kind,
            qualifier,
            low,
            high,
            ..Default::default()
        };
        let rows = metrics(&p);
        assert_eq!(rows.len(), if expected { 1 } else { 0 });
        if expected {
            let m = &rows[0];
            assert_eq!(m.name, "unsettled_input_range");
            assert_eq!(m.unit, "dBFS");
            assert_eq!(m.state, NotMeasured);
            assert!(m.value.is_none() && m.spread.is_none());
            assert_eq!(m.range, Some([low, high]));
        }
    }
}

#[test]
fn n1882_sync_spread_is_width_not_sigma_or_plusminus() {
    for [low, mid, high] in [
        [100.0, 100.0, 100.0],
        [100.0, 100.003, 100.0049],
        [100.0, 100.01, 100.0499],
        [100.0, 100.04, 100.9],
    ] {
        let p = ResultPoint {
            kind: 10,
            qualifier: 0,
            low,
            value: mid,
            high,
            ..Default::default()
        };
        let rows = metrics(&p);
        assert_eq!(rows[0].name, "loopback");
        assert_eq!(rows[0].spread, Some(high - low));
        assert_eq!(rows[0].value, Some(mid));
        let varying = ResultPoint { qualifier: 1, ..p };
        let rows = metrics(&varying);
        assert_eq!(rows[0].value, None);
        assert_eq!(rows[0].range, Some([low, high]));
        assert_eq!(rows[0].spread, None);
    }
}
