use super::*;

#[test]
fn n1824_busy_retains_original_stamp_until_1000ms_without_advancing_rebuild() {
    let (source, _) = publication();
    let known = observation(&source);
    let t0 = known.measured_at;
    let mut cache = Cache::default();
    assert_eq!(
        cache.read(&source, known, 1000, t0).unwrap().sampled_at_ms,
        1000
    );
    source.while_busy_for_test(|| {
        for ms in [1, 199, 200, 201, 1000] {
            let retained = cache
                .read(&source, known, 1000 + ms, t0 + Duration::from_millis(ms))
                .unwrap();
            assert_eq!(retained.sampled_at_ms, 1000);
            assert_eq!(cache.last_build, Some(t0));
        }
        assert!(cache
            .read(&source, known, 2001, t0 + Duration::from_millis(1001))
            .is_none());
    });
    let (source, _) = publication();
    let known = observation(&source);
    let t0 = known.measured_at;
    let mut cache = Cache::default();
    assert!(cache.read(&source, known, 1000, t0).is_some());
    let mut changed = known;
    changed.measurement_epoch += 1;
    source.while_busy_for_test(|| {
        assert!(cache
            .read(&source, changed, 1001, t0 + Duration::from_millis(1))
            .is_none());
    });
}

#[test]
fn n1824_busy_between_and_on_rebuild_ticks_does_not_remove_mix_from_30hz_rows() {
    for rate in [44_100, 48_000, 88_200, 96_000, 176_400, 192_000] {
        for block in [64u64, 512, 2048] {
            let (source, mut snapshot) = publication();
            snapshot.sample_rate = rate;
            snapshot.observed_frames = u64::from(rate);
            snapshot.active_frames = snapshot.observed_frames;
            source.publish_meter_feed(snapshot.clone(), true);
            let t0 = Instant::now();
            let mut cache = Cache::default();
            for tick in 0..1800u64 {
                let now = t0 + Duration::from_millis(tick * 1000 / 30);
                let previous = observation(&source);
                snapshot.active_frames += block;
                snapshot.observed_frames += block;
                snapshot.summary.lufs_i = Some(-20.0 + tick as f64 / 1000.0);
                source.publish_meter_feed(snapshot.clone(), true);
                let known = observation(&source);
                // Set synthetic publication timestamp to match the virtual clock;
                // actual same-scope matching uses generation/epoch/frame.
                let known = WatchObservation {
                    measured_at: now,
                    ..known
                };
                let stamp = 1000 + tick * 1000 / 30;
                if tick > 5 && tick % 30 < 3 {
                    let prior = cache.cached.as_ref().unwrap().sampled_at_ms;
                    if tick % 2 == 0 {
                        source.while_busy_for_test(|| {
                            assert_eq!(
                                cache
                                    .read(&source, known, stamp, now)
                                    .unwrap()
                                    .sampled_at_ms,
                                prior
                            );
                        });
                    } else {
                        let previous = WatchObservation {
                            measured_at: now,
                            ..previous
                        };
                        assert_eq!(
                            cache
                                .read(&source, previous, stamp, now)
                                .unwrap()
                                .sampled_at_ms,
                            prior
                        );
                    }
                } else {
                    assert!(
                        cache.read(&source, known, stamp, now).is_some(),
                        "{rate}/{block} tick {tick}"
                    );
                }
            }
            cache.select_measurement(Some(Measurement::Track));
            assert!(cache.cached.is_none());
        }
    }
}

#[test]
fn n1824_ahead_is_a_real_publish_and_never_refreshes_old_stamp() {
    let (source, mut snapshot) = publication();
    let first = observation(&source);
    let t0 = first.measured_at;
    let mut cache = Cache::default();
    assert!(cache.read(&source, first, 1000, t0).is_some());
    snapshot.active_frames += 512;
    snapshot.observed_frames += 512;
    source.publish_meter_feed(snapshot.clone(), true);
    assert!(matches!(
        source.watch_mix_snapshot(first, true),
        WatchMixRead::Ahead
    ));
    for ms in [1, 199, 200, 201, 1000] {
        assert_eq!(
            cache
                .read(&source, first, 1000 + ms, t0 + Duration::from_millis(ms))
                .unwrap()
                .sampled_at_ms,
            1000
        );
        assert_eq!(cache.last_build, Some(t0));
    }
    assert!(cache
        .read(&source, first, 2001, t0 + Duration::from_millis(1001))
        .is_none());
    // The kept value ages from the observation's own measurement time, so put
    // it on the same virtual clock as `now`.
    let current = WatchObservation {
        measured_at: t0 + Duration::from_millis(1002),
        ..observation(&source)
    };
    assert!(cache
        .read(&source, current, 2002, t0 + Duration::from_millis(1002))
        .is_some());
    snapshot.active_frames += 512;
    snapshot.observed_frames += 512;
    source.publish_meter_feed(snapshot, true);
    assert!(cache
        .read(&source, current, 2003, t0 + Duration::from_millis(1003))
        .is_some());
    let mut changed = current;
    changed.measurement_epoch += 1;
    assert!(cache
        .read(&source, changed, 2004, t0 + Duration::from_millis(1004))
        .is_none());
}
