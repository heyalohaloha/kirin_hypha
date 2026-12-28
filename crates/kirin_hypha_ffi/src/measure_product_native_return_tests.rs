use super::*;
#[test]
fn first_return_observation_does_not_reuse_old_or_partial_trial() {
    let clean = NativePilotObservation {
        active_run: 14,
        active_capture: 61,
        active_press: 9,
        capture_exact: true,
        initial_stage: true,
        automatic: true,
        actual_write_and_return: true,
    };
    assert!(clean.matches(14, 61, 9));
    for candidate in [
        (13, 61, 9),
        (14, 60, 9),
        (14, 61, 8),
        (0, 61, 9),
        (14, 0, 9),
        (14, 61, 0),
    ] {
        assert!(!clean.matches(candidate.0, candidate.1, candidate.2));
    }
    for variant in [
        NativePilotObservation {
            capture_exact: false,
            ..clean
        },
        NativePilotObservation {
            initial_stage: false,
            ..clean
        },
        NativePilotObservation {
            automatic: false,
            ..clean
        },
        NativePilotObservation {
            actual_write_and_return: false,
            ..clean
        },
    ] {
        assert!(!variant.matches(14, 61, 9));
    }
}
