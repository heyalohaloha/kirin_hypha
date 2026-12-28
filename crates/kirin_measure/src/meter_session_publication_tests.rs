use super::*;
use crate::{channel_layout::ChannelLayout, meter_session::MeterSession};

#[test]
fn watch_wire_uses_completed_monotonic_observation_not_watch_tick() {
    let cursor = Instant::now();
    let mut meter = MeterSession::new(48_000, ChannelLayout::mono()).unwrap();
    let source = MeterSessionPublication::new(meter.snapshot());
    let hundred_ms = vec![0.25; 4800];
    assert!(matches!(source.try_watch_observation(), WatchRead::Unknown));
    for i in 0..3 {
        assert!(meter.push_active(&hundred_ms));
        source.publish_observation(
            meter.snapshot(),
            cursor + Duration::from_millis(i),
            Some(true),
        );
    }
    let WatchRead::Known(finished) = source.try_watch_observation() else {
        panic!("completed sample absent")
    };
    assert_eq!(finished.measured_at, cursor + Duration::from_millis(2));
    assert_eq!(finished.levels, meter.snapshot().stereo.vu_dbfs);
    assert!(finished.levels[0].is_some());
    source.publish_observation(meter.snapshot(), cursor + Duration::from_millis(500), None);
    let WatchRead::Known(repeated) = source.try_watch_observation() else {
        panic!("unmodified sample lost")
    };
    assert_eq!(repeated.measured_at, finished.measured_at);
    meter.pause();
    source.publish_observation(meter.snapshot(), cursor, None);
    assert!(matches!(source.try_watch_observation(), WatchRead::Unknown));
}

#[test]
fn watch_wire_offline_and_unknown_require_a_whole_fresh_live_window() {
    let cursor = Instant::now();
    let mut meter = MeterSession::new(48_000, ChannelLayout::mono()).unwrap();
    let source = MeterSessionPublication::new(meter.snapshot());
    let span = vec![0.25; 4_800];
    for _ in 0..4 {
        assert!(meter.push_active(&span));
        source.publish_observation(meter.snapshot(), cursor, Some(false));
    }
    assert!(matches!(source.try_watch_observation(), WatchRead::Unknown));
    assert!(
        meter.snapshot().stereo.vu_dbfs[0].is_some(),
        "legacy meter advances offline"
    );
    for _ in 0..2 {
        assert!(meter.push_active(&span));
        source.publish_observation(meter.snapshot(), cursor, Some(true));
        assert!(matches!(source.try_watch_observation(), WatchRead::Unknown));
    }
    assert!(meter.push_active(&span));
    source.publish_observation(meter.snapshot(), cursor, Some(true));
    assert!(matches!(
        source.try_watch_observation(),
        WatchRead::Known(_)
    ));
    source.publish_observation(meter.snapshot(), cursor, Some(false));
    assert!(matches!(source.try_watch_observation(), WatchRead::Unknown));
}

#[test]
fn contended_shelf_does_not_block_legacy_publication_or_resurface_stale_fact() {
    let cursor = Instant::now();
    let mut meter = MeterSession::new(48_000, ChannelLayout::mono()).unwrap();
    let source = MeterSessionPublication::new(meter.snapshot());
    let span = vec![0.25; 4_800];
    for _ in 0..3 {
        assert!(meter.push_active(&span));
        source.publish_observation(meter.snapshot(), cursor, Some(true));
    }
    assert!(matches!(
        source.try_watch_observation(),
        WatchRead::Known(_)
    ));
    source.while_watch_busy_for_test(|| {
        assert!(matches!(source.try_watch_observation(), WatchRead::Busy));
        assert!(meter.push_active(&span));
        source.publish_observation(meter.snapshot(), cursor, Some(false));
        assert!(matches!(source.try_watch_observation(), WatchRead::Unknown));
        assert_eq!(source.try_snapshot().unwrap().active_frames, 19_200);
    });
    assert!(matches!(source.try_watch_observation(), WatchRead::Unknown));
    for _ in 0..3 {
        assert!(meter.push_active(&span));
        source.publish_observation(meter.snapshot(), cursor, Some(true));
        assert!(matches!(source.try_watch_observation(), WatchRead::Unknown));
    }
    assert!(meter.push_active(&span));
    source.publish_observation(meter.snapshot(), cursor, Some(true));
    assert!(matches!(
        source.try_watch_observation(),
        WatchRead::Known(_)
    ));
}

#[test]
fn same_generation_realtime_contention_preserves_original_observation() {
    let clock = Instant::now();
    let mut meter = MeterSession::new(48_000, ChannelLayout::mono()).unwrap();
    let source = MeterSessionPublication::new(meter.snapshot());
    let samples = vec![0.25; 4_800];
    for _ in 0..3 {
        assert!(meter.push_active(&samples));
        source.publish_observation(meter.snapshot(), clock, Some(true));
    }
    let WatchRead::Known(original) = source.try_watch_observation() else {
        panic!("no completed source window");
    };
    assert!(meter.push_active(&samples));
    let advanced = meter.snapshot();
    for _ in 0..10_000 {
        source.while_watch_busy_for_test(|| {
            source.publish_observation(
                advanced.clone(),
                clock + Duration::from_millis(500),
                Some(true),
            );
            assert!(matches!(source.try_watch_observation(), WatchRead::Busy));
        });
        let WatchRead::Known(retained) = source.try_watch_observation() else {
            panic!("known realtime shelf retired on contention");
        };
        assert_eq!(
            (
                retained.generation,
                retained.frames,
                retained.measured_at,
                retained.levels
            ),
            (original.generation, original.frames, clock, original.levels)
        );
    }
    source.publish_observation(advanced, clock + Duration::from_millis(600), Some(true));
    let WatchRead::Known(resumed) = source.try_watch_observation() else {
        panic!("contention unnecessarily restarted the realtime window");
    };
    assert!(resumed.frames > original.frames);
    assert_eq!(resumed.measured_at, clock + Duration::from_millis(600));
}

#[test]
fn true_discontinuities_still_retire_under_contention() {
    let clock = Instant::now();
    let samples = vec![0.25; 4_800];
    for case in ["offline", "paused", "new_generation", "source_unknown"] {
        let mut meter = MeterSession::new(48_000, ChannelLayout::mono()).unwrap();
        let source = MeterSessionPublication::new(meter.snapshot());
        for _ in 0..3 {
            assert!(meter.push_active(&samples));
            source.publish_observation(meter.snapshot(), clock, Some(true));
        }
        assert!(matches!(
            source.try_watch_observation(),
            WatchRead::Known(_)
        ));
        assert!(meter.push_active(&samples));
        let mut changed = meter.snapshot();
        let realtime = match case {
            "offline" => Some(false),
            "paused" => {
                changed.state = MeterSessionState::Paused;
                Some(true)
            }
            "new_generation" => {
                changed.generation += 1;
                Some(true)
            }
            _ => None,
        };
        let later = clock + Duration::from_millis(500);
        source.while_watch_busy_for_test(|| {
            source.publish_observation(changed, later, realtime);
            assert!(
                matches!(source.try_watch_observation(), WatchRead::Unknown),
                "{case}"
            );
        });
        assert!(
            matches!(source.try_watch_observation(), WatchRead::Unknown),
            "{case}"
        );
    }
}
