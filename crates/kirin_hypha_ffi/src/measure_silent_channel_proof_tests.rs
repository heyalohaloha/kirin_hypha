use super::*;
fn p(l: &[f32], r: &[f32], out: &[f32], expected: u8, complete: bool) -> SilentChannelProof {
    SilentChannelProof::from_capture(expected, [Some(l), Some(r)], out, 2, complete)
}
#[test]
fn exact_signed_zero_only_and_every_take() {
    let x = [0.2f32, -0.1];
    let z = [0., -0.];
    let only_l = p(&x, &x, &[0., 0.2, -0., -0.1], 3, true);
    let only_r = p(&x, &x, &[0.2, 0., -0.1, -0.], 3, true);
    let both = p(&x, &x, &[0., -0., -0., 0.], 3, true);
    let lsb = p(&x, &x, &[0.2, 1. / 8388608., -0.1, -1. / 8388608.], 3, true);
    let nan = p(&x, &x, &[0.2, f32::NAN, -0.1, 0.], 3, true);
    let partial = p(&x, &x, &[0.2, 0.3, -0.1, 0.], 3, true);
    assert_eq!(SilentChannelProof::all_takes(&[only_l; 3], 3).mask(), 1);
    assert_eq!(SilentChannelProof::all_takes(&[only_r; 3], 3).mask(), 2);
    assert_eq!(SilentChannelProof::all_takes(&[both; 3], 3).mask(), 3);
    // Existing early skip: actual one take is the entire item, no extra emissions.
    assert_eq!(SilentChannelProof::all_takes(&[only_l], 1).mask(), 1);
    assert_eq!(SilentChannelProof::all_takes(&[both], 1).mask(), 3);
    for proof in [lsb, nan, partial] {
        assert_eq!(SilentChannelProof::all_takes(&[proof; 3], 3).mask(), 0);
    }
    assert_eq!(
        SilentChannelProof::all_takes(&[only_r, lsb, only_r], 3).mask(),
        0
    );
    // (a) planned excitation absent, (b) PRE zero, (c) missing, (d) missing one repeat.
    assert_eq!(p(&x, &z, &[0.2, 0., -0.1, 0.], 1, true).mask(), 0);
    assert_eq!(p(&x, &z, &[0.2, 0., -0.1, 0.], 3, true).mask(), 0);
    assert_eq!(p(&x, &x, &[0.2, 0., -0.1, 0.], 3, false).mask(), 0);
    assert_eq!(SilentChannelProof::all_takes(&[only_r; 2], 3).mask(), 0);
    assert_eq!(
        p(&x, &x, &[0.2, 0., -0.1, f32::INFINITY], 3, true).mask(),
        0
    );
}
