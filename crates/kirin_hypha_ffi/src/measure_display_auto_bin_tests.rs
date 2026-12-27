use super::*;
#[test]
fn file_bin_qualifier_and_reason_must_agree() {
    let raw = FileBin {
        x: 100.,
        value: [100., -3., -6., -8., -2.],
        mask: 63,
        reason: c"BELOW FLOOR".as_ptr(),
    };
    let result = unsafe { raw.copy() }.unwrap();
    assert_eq!(result.state, State::BelowFloor);
    assert!([
        result.pre,
        result.post,
        result.delta,
        result.low,
        result.high
    ]
    .into_iter()
    .all(|x| x.is_none()));
    let range = FileBin {
        reason: c"VARYING".as_ptr(),
        ..raw
    };
    let result = unsafe { range.copy() }.unwrap();
    assert_eq!(result.state, State::Varying);
    assert_eq!(result.pre, Some(100.));
    assert_eq!(result.low, Some(-8.));
    assert_eq!(result.high, Some(-2.));
    assert!(result.post.is_none() && result.delta.is_none());
    let missing = FileBin {
        mask: 0,
        reason: c"".as_ptr(),
        ..range
    };
    let result = unsafe { missing.copy() }.unwrap();
    assert_eq!(result.state, State::NotMeasured);
    assert!(!result.reason.is_empty());
}
