use super::*;
#[test]
fn pink_range_never_populates_value() {
    let row = FileBin {
        x: 31.5,
        value: [0., 0., 0., -3., 3.],
        mask: 24,
        reason: c"VARYING".as_ptr(),
    };
    let b = unsafe { row.copy() }.unwrap();
    assert_eq!(b.state, State::Varying);
    assert!(b.post.is_none() && b.pre.is_none() && b.delta.is_none());
    assert_eq!((b.low, b.high), (Some(-3.), Some(3.)));
}
#[test]
fn pink_uncertainty_stays_low_coherence_without_value() {
    let row = FileBin {
        x: 31.5,
        value: [0.; 5],
        mask: 0,
        reason: c"Noise keeps this from settling on one value.".as_ptr(),
    };
    let b = unsafe { row.copy() }.unwrap();
    assert_eq!(b.state, State::NotMeasured);
    assert!(b.post.is_none() && b.low.is_none() && b.high.is_none());
}
