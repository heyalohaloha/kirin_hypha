use super::*;

fn summary(i: f64) -> SessionSummary {
    SessionSummary {
        lufs_i: Some(i),
        lra: Some(4.0),
        max_true_peak: Some(-0.5),
        layout: None,
    }
}

#[test]
fn successful_generation_is_live_finalized_held_then_dismissed() {
    let store = RecordDisplayStore::default();
    store.begin(7);
    store.mark_measure_started(7);
    store.publish_measure(
        7,
        MeasureResult {
            lufs_m: Some(-14.0),
            computed: true,
            ..MeasureResult::default()
        },
        summary(-14.5),
    );
    store.request_stop(7);
    assert_eq!(store.snapshot().status, RecordDisplayStatus::Finalizing);
    store.finalize(7, Some(summary(-14.2)));
    let held = store.snapshot();
    assert_eq!(held.status, RecordDisplayStatus::Finalized);
    assert_eq!(held.summary.and_then(|value| value.lufs_i), Some(-14.2));
    store.dismiss_on_watch_result();
    assert_eq!(store.snapshot().status, RecordDisplayStatus::Dismissed);
}

#[test]
fn stop_before_measure_entry_finalizes_empty_without_hanging() {
    let store = RecordDisplayStore::default();
    store.begin(1);
    store.request_stop(1);
    let snapshot = store.snapshot();
    assert_eq!(snapshot.status, RecordDisplayStatus::Finalized);
    assert!(snapshot.measure.is_none());
    assert!(snapshot.summary.is_none());
}

#[test]
fn measure_entry_racing_with_stop_reopens_empty_result_for_finalization() {
    let store = RecordDisplayStore::default();
    store.begin(4);
    store.request_stop(4);
    assert_eq!(store.snapshot().status, RecordDisplayStatus::Finalized);
    store.mark_measure_started(4);
    let snapshot = store.snapshot();
    assert_eq!(snapshot.status, RecordDisplayStatus::Finalizing);
    assert!(snapshot.measure_started);
}

#[test]
fn stale_generation_callbacks_cannot_overwrite_next_record() {
    let store = RecordDisplayStore::default();
    store.begin(2);
    store.begin(3);
    store.publish_measure(2, MeasureResult::default(), summary(-30.0));
    store.finalize(2, Some(summary(-30.0)));
    let snapshot = store.snapshot();
    assert_eq!(snapshot.generation, 3);
    assert_eq!(snapshot.status, RecordDisplayStatus::Live);
    assert!(snapshot.summary.is_none());
}

#[test]
fn failed_finalize_discards_live_integrated_value() {
    let store = RecordDisplayStore::default();
    store.begin(4);
    store.mark_measure_started(4);
    store.publish_measure(4, MeasureResult::default(), summary(-12.0));
    store.request_stop(4);
    store.mark_unavailable(4);
    let snapshot = store.snapshot();
    assert_eq!(snapshot.status, RecordDisplayStatus::Unavailable);
    assert!(snapshot.summary.is_none());
}

fn pair(project_hash: &str, pre_instance_id: &str, binding_generation: u64) -> RecordDisplayPair {
    RecordDisplayPair {
        project_hash: project_hash.into(),
        pre_instance_id: pre_instance_id.into(),
        binding_generation,
    }
}

#[test]
fn stale_delta_is_materialized_from_last_active_for_result_hold() {
    let store = RecordDisplayStore::default();
    store.begin(5);
    store.mark_measure_started(5);
    store.publish_delta(
        5,
        DeltaResult {
            mode: DeltaMode::Stale,
            last_active: Some(DeltaSnapshot {
                lufs: Some(1.0),
                lufs_s: Some(2.0),
                ..DeltaSnapshot::default()
            }),
            ..DeltaResult::default()
        },
        Some(pair("project-a", "pre-a", 1)),
    );
    let snapshot = store.snapshot();
    assert_eq!(snapshot.pair, Some(pair("project-a", "pre-a", 1)));
    let delta = snapshot.delta.expect("delta");
    assert_eq!(delta.mode, DeltaMode::Stale);
    assert_eq!(delta.lufs, Some(1.0));
    assert_eq!(delta.lufs_s, Some(2.0));
}

#[test]
fn delta_before_measure_entry_cannot_contaminate_empty_record() {
    let store = RecordDisplayStore::default();
    store.begin(6);
    store.publish_delta(
        6,
        DeltaResult {
            lufs: Some(1.0),
            lufs_s: Some(2.0),
            ..DeltaResult::default()
        },
        Some(pair("project-a", "pre-old", 1)),
    );
    store.request_stop(6);

    let snapshot = store.snapshot();
    assert_eq!(snapshot.status, RecordDisplayStatus::Finalized);
    assert!(!snapshot.measure_started);
    assert!(snapshot.delta.is_none());
    assert!(snapshot.pair.is_none());
}

#[test]
fn pair_identity_is_frozen_per_record_generation() {
    let store = RecordDisplayStore::default();
    store.begin(8);
    store.mark_measure_started(8);
    store.publish_delta(
        8,
        DeltaResult {
            lufs: Some(1.0),
            ..Default::default()
        },
        Some(pair("project-a", "pre-original", 1)),
    );
    store.request_stop(8);
    store.publish_delta(
        8,
        DeltaResult {
            lufs: Some(9.0),
            ..Default::default()
        },
        Some(pair("project-b", "pre-original", 1)),
    );
    let snapshot = store.snapshot();
    assert_eq!(snapshot.pair, Some(pair("project-a", "pre-original", 1)));
    assert_eq!(snapshot.delta.unwrap().lufs, Some(1.0));

    for stale in [
        pair("project-a", "different-pre", 1),
        pair("project-a", "pre-original", 2),
    ] {
        store.publish_delta(
            8,
            DeltaResult {
                lufs: Some(9.0),
                ..Default::default()
            },
            Some(stale),
        );
        let snapshot = store.snapshot();
        assert_eq!(snapshot.pair, Some(pair("project-a", "pre-original", 1)));
        assert_eq!(snapshot.delta.unwrap().lufs, Some(1.0));
    }

    store.begin(9);
    assert!(store.snapshot().pair.is_none());
}

#[test]
fn wav_binding_notice_is_generation_bound_and_nonblocking() {
    let store = RecordDisplayStore::default();
    store.begin(1);
    store.set_wav_binding_pending(1, true);
    assert_eq!(store.try_wav_binding_pending(1), Some(false));
    store.request_stop(1);
    store.set_wav_binding_pending(1, true);
    assert_eq!(store.try_wav_binding_pending(1), Some(true));
    let guard = store.lock();
    assert_eq!(store.try_wav_binding_pending(1), None);
    drop(guard);
    store.begin(2);
    store.set_wav_binding_pending(1, true);
    assert_eq!(store.try_wav_binding_pending(2), Some(false));
    store.request_stop(2);
    store.set_wav_binding_pending(2, true);
    store.abandon(2);
    assert_eq!(store.try_wav_binding_pending(2), Some(false));
}
