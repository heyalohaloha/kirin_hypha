use super::*;

fn exact(position_samples: i64, epoch: u64) -> MeterClockStart {
    MeterClockStart {
        position_samples: Some(position_samples),
        epoch: Some(epoch),
        source: CaptureClockSource::ProjectTimeline,
        ..MeterClockStart::default()
    }
}

#[test]
fn arbitrary_callback_chunks_map_one_exact_observation_endpoint() {
    let mut tracker = MeterClockTracker::new();
    tracker.push_span(1_200, exact(10_000, 7));
    tracker.push_span(3_600, exact(11_200, 7));
    let point = tracker.consume_observation(4_800);
    assert!(point.usable_for_history);
    assert_eq!(point.run_id, 1);
    assert_eq!(point.timeline_endpoint_samples, Some(14_800));
    assert_eq!(point.timeline_source, CaptureClockSource::ProjectTimeline);
}

#[test]
fn observation_crossing_a_transport_jump_is_not_given_a_false_endpoint() {
    let mut tracker = MeterClockTracker::new();
    tracker.push_span(2_400, exact(10_000, 1));
    tracker.push_span(2_400, exact(30_000, 2));
    let mixed = tracker.consume_observation(4_800);
    assert!(!mixed.usable_for_history);
    assert_eq!(mixed.timeline_endpoint_samples, None);
    assert_eq!(mixed.timeline_source, CaptureClockSource::Unknown);

    tracker.push_span(4_800, exact(32_400, 2));
    let resumed = tracker.consume_observation(4_800);
    assert!(resumed.usable_for_history);
    assert_eq!(resumed.run_id, 2);
    assert_eq!(resumed.run_origin, ClockRunOrigin::ClockDiscontinuity);
    assert_eq!(resumed.timeline_endpoint_samples, Some(37_200));
}

#[test]
fn explicit_pause_and_raw_clock_jump_have_distinct_run_origins() {
    let mut tracker = MeterClockTracker::new();
    tracker.push_span(4_800, exact(0, 1));
    let initial = tracker.consume_observation(4_800);
    assert_eq!(initial.run_origin, ClockRunOrigin::Initial);
    tracker.break_continuity();
    tracker.push_span(4_800, exact(9_600, 1));
    let resumed = tracker.consume_observation(4_800);
    assert_eq!(resumed.run_origin, ClockRunOrigin::AfterPause);
    tracker.push_span(4_800, exact(48_000, 1));
    let jumped = tracker.consume_observation(4_800);
    assert_eq!(jumped.run_origin, ClockRunOrigin::ClockDiscontinuity);
}

#[test]
fn unknown_host_clock_keeps_session_relative_history_usable() {
    let mut tracker = MeterClockTracker::new();
    tracker.push_span(4_800, MeterClockStart::unknown());
    let point = tracker.consume_observation(4_800);
    assert!(point.usable_for_history);
    assert_eq!(point.run_id, 1);
    assert_eq!(point.timeline_endpoint_samples, None);
}

#[test]
fn studio_pro_pdc_zero_clamp_does_not_create_a_false_exact_observation() {
    // Windows Studio Pro 8.1.2, 48 kHz, 528-frame callbacks, 4096-sample delay.
    // Observed POST project starts: eight zeros, then 128, 656, ... . Raw
    // continuous time starts at -4096, but is not yet an admission authority.
    let mut tracker = MeterClockTracker::new();
    for _ in 0..8 {
        tracker.push_span(528, exact(0, 1));
    }
    for index in 0..20 {
        tracker.push_span(528, exact(128 + index * 528, 1));
    }
    let mixed = tracker.consume_observation(4_800);
    assert!(!mixed.usable_for_history);
    assert_eq!(mixed.timeline_endpoint_samples, None);
    assert_eq!(mixed.timeline_source, CaptureClockSource::Unknown);
    let contiguous = tracker.consume_observation(4_800);
    assert!(contiguous.usable_for_history);
    assert_eq!(contiguous.timeline_endpoint_samples, Some(9_600 - 4_096));
    // This only establishes a contiguous 100 ms point, NOT a 400 ms window
    // or common PRE/POST occurrence. Those remain separate requirements.
}

#[test]
fn studio_pro_loop_wrap_is_a_boundary_even_without_an_epoch_change() {
    // Real PRE loop transition: a 528-frame block at 1_151_568 straddles
    // the 1_152_000-frame cycle, followed by project 96. Project alone
    // cannot describe the samples inside that straddling block.
    let mut tracker = MeterClockTracker::new();
    tracker.push_span(528, exact(1_151_568, 1));
    tracker.push_span(528, exact(96, 1));
    let mixed = tracker.consume_observation(1_056);
    assert!(!mixed.usable_for_history);
    assert_eq!(mixed.timeline_endpoint_samples, None);
}

#[test]
fn a_return_is_no_longer_than_the_time_spent_elsewhere() {
    let heard = |position| MeterClockStart {
        heard: Some(HeardAt {
            ns: 5_000_000_000,
            rate: 48_000,
        }),
        ..exact(position, 1)
    };
    let returned = |spans: &[(u64, i64)]| {
        let mut tracker = MeterClockTracker::new();
        let mut last = 0;
        for &(frames, position) in spans {
            tracker.push_span(frames, heard(position));
            last = tracker.consume_observation(frames).returned;
        }
        last
    };
    // A 2 s LOOP, entered at its start or shortly before its end.
    assert_eq!(returned(&[(96_000, 0), (96_000, 0), (4_800, 0)]), 96_000);
    assert_eq!(
        returned(&[(48_000, 48_000), (96_000, 0), (4_800, 0)]),
        96_000
    );
    // 10 s, 100 ms at 30 s, then back to 9.5 s: that music was heard 0.6 s ago, not 20 s ago.
    assert_eq!(
        returned(&[(480_000, 0), (4_800, 1_440_000), (4_800, 456_000)]),
        19_200
    );
    assert_eq!(returned(&[(480_000, 0), (4_800, 480_000)]), 0);
}
