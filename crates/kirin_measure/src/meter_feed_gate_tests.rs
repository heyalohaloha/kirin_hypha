use super::*;
use crate::meter_session::MeterSessionState;

fn session() -> Arc<Mutex<MeterSession>> {
    Arc::new(Mutex::new(
        MeterSession::new_in_epoch(48_000, ChannelLayout::stereo(), 1).unwrap(),
    ))
}
fn capture(tracker: &RecordTakeTracker, active: bool, position: i64, frames: u64) {
    tracker.note_meter_active(active);
    tracker.note_capture_window(true, position, frames);
}
fn plan(
    tracker: &RecordTakeTracker,
    before: u64,
    samples: usize,
) -> capture_plan::CaptureChunkPlan {
    capture_plan::capture_chunk_plan(tracker, before, samples, 2, 48_000)
}

#[test]
fn an_inactive_edge_feeds_the_active_tail_before_pausing() {
    let tracker = RecordTakeTracker::new();
    capture(&tracker, true, 0, 4_800);
    tracker.note_meter_active(false);
    let session = session();
    let input = vec![0.25; 9_600];
    let feed = MeterFeed {
        tracker: &tracker,
        session: Some(&session),
        publication: None,
        n_channels: 2,
        fallback_active: false,
    };
    assert!(feed.feed(&input, 0, plan(&tracker, 0, input.len()), 0));
    pause_meter_session(Some(&session), None);
    let measured = session.lock().unwrap().snapshot();
    assert_eq!(measured.active_frames, 4_800);
    assert_eq!(measured.state, MeterSessionState::Paused);
}

#[test]
fn record_mode_feeds_only_samples_pushed_while_active() {
    let tracker = RecordTakeTracker::new();
    capture(&tracker, true, 0, 4_800);
    capture(&tracker, false, 4_800, 4_800);
    capture(&tracker, true, 9_600, 4_800);
    let session = session();
    let input = vec![0.25; 28_800];
    let feed = MeterFeed {
        tracker: &tracker,
        session: Some(&session),
        publication: None,
        n_channels: 2,
        fallback_active: true,
    };
    feed.feed(&input, 0, plan(&tracker, 0, input.len()), 0);
    assert_eq!(session.lock().unwrap().snapshot().active_frames, 9_600);
}

#[test]
fn duplicate_frame_edges_use_the_latest_producer_state() {
    let tracker = RecordTakeTracker::new();
    tracker.note_meter_active(true);
    tracker.note_meter_active(false);
    capture(&tracker, true, 0, 4_800);
    let session = session();
    let feed = MeterFeed {
        tracker: &tracker,
        session: Some(&session),
        publication: None,
        n_channels: 2,
        fallback_active: false,
    };
    feed.feed(&vec![0.25; 9_600], 0, plan(&tracker, 0, 9_600), 0);
    assert_eq!(session.lock().unwrap().snapshot().active_frames, 4_800);
}

#[test]
fn replayed_record_prefix_never_enters_meter_session_twice() {
    let tracker = RecordTakeTracker::new();
    capture(&tracker, true, 0, 9_600);
    let session = session();
    let feed = MeterFeed {
        tracker: &tracker,
        session: Some(&session),
        publication: None,
        n_channels: 2,
        fallback_active: false,
    };
    feed.feed(&vec![0.25; 9_600], 0, plan(&tracker, 0, 9_600), 0);
    feed.feed(&vec![0.25; 19_200], 0, plan(&tracker, 0, 19_200), 9_600);
    assert_eq!(session.lock().unwrap().snapshot().active_frames, 9_600);
}

#[test]
fn unknown_activity_history_keeps_the_existing_fallback_without_inventing_frames() {
    for fallback in [false, true] {
        let tracker = RecordTakeTracker::new();
        let session = session();
        let feed = MeterFeed {
            tracker: &tracker,
            session: Some(&session),
            publication: None,
            n_channels: 2,
            fallback_active: fallback,
        };
        feed.feed(&[0.25; 20], 0, capture_plan::CaptureChunkPlan::default(), 0);
        assert_eq!(
            session.lock().unwrap().snapshot().active_frames,
            if fallback { 10 } else { 0 }
        );
    }
}

#[test]
fn empty_invalid_and_fully_replayed_input_does_not_advance_meter_session() {
    let tracker = RecordTakeTracker::new();
    capture(&tracker, true, 0, 4_800);
    let session = session();
    let feed = MeterFeed {
        tracker: &tracker,
        session: Some(&session),
        publication: None,
        n_channels: 2,
        fallback_active: true,
    };
    let plan = plan(&tracker, 0, 9_600);
    assert!(!feed.feed(&[], 0, plan, 0));
    assert!(!feed.feed(&[f64::NAN, 0.0], 0, plan, 0));
    assert!(!feed.feed(&[0.25, 0.25], 0, plan, 2));
    assert!(!feed.feed(&[0.25, 0.25], 0, plan, 1));
    assert_eq!(session.lock().unwrap().snapshot().active_frames, 0);
}

#[test]
fn w5_watch_proves_only_popped_and_observed_stereo_frames() {
    use crate::watch_playback_pass::w5::{ingress, AcceptedWatchRange};
    let tracker = RecordTakeTracker::new();
    let session = session();
    let (mut pcm, consumer) = rtrb::RingBuffer::new(9_600);
    let (mut receipts, consumer) = ingress::pair(consumer);
    let mut watch = MeasureSampleConsumer::watch(consumer);
    let mut scratch = Vec::with_capacity(9_600);
    let feed = MeterFeed {
        tracker: &tracker,
        session: Some(&session),
        publication: None,
        n_channels: 2,
        fallback_active: true,
    };
    for i in 0_u64..5 {
        let frame = i * 4_800;
        capture(&tracker, true, frame as i64, 4_800);
        if i < 4 {
            let span = ingress::W5QueuedReceipt::new(
                AcceptedWatchRange {
                    ring_incarnation: 1,
                    first_sample: frame * 2,
                    end_sample: (frame + 4_800) * 2,
                    capture_epoch: tracker.admitted_capture_epoch(),
                    callback_id: i + 1,
                },
                ingress::W5MeterReceipt {
                    pre_owner: [1, 2],
                    pre_run: 1,
                    local_run: 1,
                    clock_revision: 1,
                    format_generation: 1,
                    project_start: frame as i64,
                    pre_processing_start: frame as i64 + 480,
                    rate: 48_000,
                    channels: 2,
                    ..ingress::W5MeterReceipt::default()
                },
                2,
            )
            .unwrap();
            assert!(receipts.push(span).is_ok());
        }
        for _ in 0..9_600 {
            assert!(pcm.push(0.25).is_ok());
        }
        // Two drains of the same accepted stereo block. The first does not close a meter cell.
        for half in 0_u64..2 {
            scratch.clear();
            for _ in 0..4_800 {
                scratch.push(f64::from(watch.pop().unwrap()));
            }
            let before = frame + half * 2_400;
            let plan = plan(&tracker, before, scratch.len());
            assert!(feed.feed_watch(&scratch, before, plan, &mut watch, before * 2));
            let latest = session.lock().unwrap().latest_w5_measurement().cloned();
            if i == 3 && half == 1 {
                let (measured, windows) = latest.unwrap();
                assert_eq!(measured.wire.endpoint, Some(19_200));
                let window = windows.short_400ms.unwrap();
                assert_eq!(
                    (window.start.project_start, window.project_end),
                    (0, 19_200)
                );
                assert_eq!(
                    (window.start.pre_processing_start, window.pre_processing_end),
                    (480, 19_680)
                );
                assert!(windows.long_3s.is_none());
            } else if i < 3 || (i == 4 && half == 1) {
                assert!(latest.is_none());
            }
        }
    }
    assert_eq!(session.lock().unwrap().snapshot().active_frames, 24_000);
}

#[test]
fn rejected_producer_callback_cuts_only_the_next_accepted_chunk() {
    let tracker = RecordTakeTracker::new();
    capture(&tracker, true, 0, 4800);
    tracker.stage_missing_audio();
    capture(&tracker, true, 4800, 9600); // even contiguous host position cannot hide known loss
    let first = plan(&tracker, 0, 9600);
    let next = plan(&tracker, 4800, 9600);
    let later = plan(&tracker, 9600, 9600);
    assert!(!first.missing_before && next.missing_before && !later.missing_before);
    assert_ne!(first.capture_epoch, next.capture_epoch);
    let session = session();
    let feed = MeterFeed {
        tracker: &tracker,
        session: Some(&session),
        publication: None,
        n_channels: 2,
        fallback_active: true,
    };
    assert!(feed.feed(&vec![0.1; 9600], 0, first, 0));
    assert!(feed.feed(&vec![0.1; 9600], 4800, next, 0));
    assert!(feed.feed(&vec![0.1; 9600], 9600, later, 0));
    let end = session.lock().unwrap().snapshot();
    assert_eq!(end.active_frames, 14400); // admitted real frames only
    assert!(end.current.lufs_m.is_none()); // only two fresh 100ms windows after drop
}

#[test]
fn accepted_frame_gap_not_project_coordinate_is_missing_audio() {
    let mut s = MeterSession::new(48000, ChannelLayout::stereo()).unwrap();
    assert!(!s.note_capture_chunk(Some(0), 4800, false));
    assert!(s.push_active_at(&vec![0.1; 9600], MeterClockStart::unknown()));
    // A same-position loop can be genuine; its accepted ordinal still follows.
    assert!(!s.note_capture_chunk(Some(4800), 4800, false));
    // Missing accepted ordinal is separate from project position; no sample fabricated.
    assert!(s.note_capture_chunk(Some(14400), 4800, false));
    assert_eq!(s.snapshot().active_frames, 4800);
    assert!(!s.note_capture_chunk(None, 4800, false));
}
