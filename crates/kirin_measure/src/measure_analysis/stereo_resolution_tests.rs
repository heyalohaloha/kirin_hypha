use super::*;
#[test]
fn phase_and_gain_witnesses_are_not_interchangeable() {
    let only_gain = Witness {
        gain: true,
        phase: false,
        tail_cut: false,
    };
    let only_phase = Witness {
        gain: false,
        phase: true,
        tail_cut: false,
    };
    assert!(only_gain.gain && !only_gain.phase);
    assert!(!only_phase.gain && only_phase.phase);
}
