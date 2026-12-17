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
fn winning_bins_remain_distinct_even_when_interpolated_lags_tie() {
    for (initial, subsequent) in [(100_usize, 101_usize), (101, 100)] {
        let interpolated = |bin| bin as f64 + if bin == 100 { 0.5 } else { -0.5 };
        assert_eq!(interpolated(initial), interpolated(subsequent));
        for channel in 0..2 {
            let mut origin = handoff::MarkerOrigin::default();
            let original = [Some(initial), Some(initial)];
            assert!(origin.check(true, original));
            for _ in 0..4 {
                assert!(origin.check(false, original));
            }
            let mut shifted = original;
            shifted[channel] = Some(subsequent);
            assert!(!origin.check(false, shifted));
            assert!(origin.changed);
            assert!(!origin.check(false, original));
        }
    }
}

#[test]
fn unproven_or_replaced_first_mark_is_never_a_baseline() {
    let mono = [Some(0), None];
    let mut missing = handoff::MarkerOrigin::default();
    assert!(!missing.check(false, mono));
    assert!(!missing.check(true, mono));
    let mut fresh = handoff::MarkerOrigin::default();
    assert!(fresh.check(true, mono));
    assert!(fresh.check(false, mono));
    assert!(!fresh.check(true, mono));
    assert!(fresh.changed);
}
