use super::*;
#[test]
fn curve_bin_proof_does_not_serialize_unproved_scalar() {
    let mut b = Bin {
        x: 100.,
        pre: Some(100.),
        post: Some(-3.),
        delta: Some(-6.),
        low: None,
        high: None,
        state: State::Measured,
        reason: String::new(),
    };
    assert!(b.proof_consistent());
    for state in [
        State::LowCoherence,
        State::BelowFloor,
        State::OutOfRange,
        State::Uncalibrated,
        State::DelayUnstable,
        State::NotMeasured,
        State::Changed,
    ] {
        b.state = state;
        b.reason = "NO QUALIFIED RESPONSE".into();
        assert!(!b.proof_consistent());
    }
    b.state = State::Varying;
    b.reason = "VARYING".into();
    assert!(!b.proof_consistent());
    b.post = None;
    b.delta = None;
    b.low = Some(-6.);
    b.high = Some(-2.);
    assert!(b.proof_consistent());
    b.high = Some(-7.);
    assert!(!b.proof_consistent());
    b.state = State::Measured;
    b.reason = "BELOW FLOOR".into();
    assert!(!b.proof_consistent());
}
