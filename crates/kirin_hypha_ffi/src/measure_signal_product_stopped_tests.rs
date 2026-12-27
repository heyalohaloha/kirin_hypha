use super::*;
use kirin_measure::CaptureClockSource as Basis;

#[test]
fn pair_axis_is_not_a_native_stamp() {
    assert_eq!(Basis::from_abi(4), Basis::Unknown);
    assert_eq!(Basis::from_probe_abi(4), Basis::StoppedPair);
    assert_eq!(Basis::from_probe_abi(2), Basis::AudioRenderTimeline);
    assert_eq!(Basis::from_probe_abi(1), Basis::Unknown);
    assert_eq!(Basis::StoppedPair.as_str(), None);
    let clock = ProbeRenderClock {
        source: Basis::StoppedPair,
        clock_id: 7,
        epoch: 11,
        position: 0,
    };
    assert_eq!(clock.end(512), Some(512));
    for invalid in [
        ProbeRenderClock {
            clock_id: 0,
            ..clock
        },
        ProbeRenderClock { epoch: 0, ..clock },
        ProbeRenderClock {
            position: -1,
            ..clock
        },
        ProbeRenderClock {
            position: i64::MAX,
            ..clock
        },
        ProbeRenderClock {
            source: Basis::Unknown,
            ..clock
        },
        ProbeRenderClock {
            source: Basis::ProjectTimeline,
            ..clock
        },
    ] {
        assert_eq!(invalid.end(512), None);
    }
}

#[test]
fn a_moved_path_is_refused_and_a_drifting_one_within_two_ms_is_not() {
    for channel in 0..2 {
        let mut origin = handoff::MarkerOrigin::default();
        let original = [Some(100), Some(100)];
        assert!(origin.check(true, original, 48_000));
        let mut moved = original;
        for near in [101, 99, 196, 4] {
            moved[channel] = Some(near);
            assert!(origin.check(false, moved, 48_000), "{near}");
        }
        moved[channel] = Some(197); // from the first pilot, never from the last one
        assert!(!origin.check(false, moved, 48_000));
        assert!(origin.changed);
        assert!(!origin.check(false, original, 48_000));
    }
    let mut lost = handoff::MarkerOrigin::default();
    assert!(lost.check(true, [Some(0), Some(0)], 48_000));
    assert!(!lost.check(false, [Some(0), None], 48_000));
}

#[test]
fn unproven_or_replaced_first_mark_is_never_a_baseline() {
    let mono = [Some(0), None];
    let mut missing = handoff::MarkerOrigin::default();
    assert!(!missing.check(false, mono, 48_000));
    assert!(!missing.check(true, mono, 48_000));
    let mut saw_main_but_not_leading = handoff::MarkerOrigin::default();
    saw_main_but_not_leading.reject_unverified_first();
    assert!(saw_main_but_not_leading.changed);
    assert!(!saw_main_but_not_leading.check(false, mono, 48_000));
    assert!(!saw_main_but_not_leading.check(true, mono, 48_000));
    let mut fresh = handoff::MarkerOrigin::default();
    assert!(fresh.check(true, mono, 48_000));
    assert!(fresh.check(false, mono, 48_000));
    assert!(!fresh.check(true, mono, 48_000));
    assert!(fresh.changed);
}
