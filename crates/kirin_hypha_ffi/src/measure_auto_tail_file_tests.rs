use super::*;
#[test]
fn tail_cut_is_out_of_range_and_never_a_measured_zero() {
    let mut b = FileBin {
        x: 16000.,
        value: [0.; 5],
        mask: 0,
        reason: c"The sweep ended before this frequency settled.".as_ptr(),
    };
    let got = unsafe { b.copy() }.unwrap();
    assert_eq!(got.state, State::OutOfRange);
    assert_eq!(got.post, None);
    assert_eq!(got.reason, "The sweep ended before this frequency settled.");
    b.mask = 34;
    assert!(unsafe { b.copy() }.is_none());
}
