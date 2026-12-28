use super::*;
use crate::channel_layout::ChannelLayout;

fn block(playing: bool, pos: i64, frames: usize) -> HostBlock {
    HostBlock {
        playing: Some(playing),
        position: playing.then_some(pos),
        frames,
        sample_rate: 48_000,
        offline: false,
        loop_points: None,
    }
}

#[test]
fn zero_sample_stop_is_committed_after_its_own_pcm() {
    let (mut tx, mut rx) = playback_ingress(3, 4, 1, 4).unwrap();
    let mut meter = HostPlaybackMeter::new(1, 1, ChannelLayout::mono());
    let mut runs = Vec::new();
    assert!(tx.push(&[], block(false, 0, 0)));
    assert!(tx.push(&[0.1; 4], block(true, 10, 4)));
    assert!(tx.push(&[], block(false, 0, 0)));
    while rx.consume_next(&mut meter, |r| runs.push(r)).unwrap() {}
    assert_eq!(runs.len(), 1);
    assert_eq!((runs[0].begin, runs[0].end), (0, 4));
    assert!(!runs[0].incomplete);
}

#[test]
fn a_full_receipt_queue_drops_pcm_and_marks_even_a_lost_empty_edge() {
    let (mut tx, mut rx) = playback_ingress(1, 4, 1, 4).unwrap();
    let mut meter = HostPlaybackMeter::new(1, 1, ChannelLayout::mono());
    let mut runs = Vec::new();
    assert!(tx.push(&[], block(false, 0, 0)));
    assert!(rx.consume_next(&mut meter, |r| runs.push(r)).unwrap());
    assert!(tx.push(&[0.1], block(true, 10, 1)));
    assert!(!tx.push(&[], block(false, 0, 0)));
    assert!(!tx.push(&[0.9], block(true, 0, 1)));
    assert_eq!(tx.pcm.slots(), 3); // no orphan PCM
    assert!(rx.consume_next(&mut meter, |r| runs.push(r)).unwrap());
    assert!(tx.push(&[], block(false, 0, 0)));
    assert!(rx.consume_next(&mut meter, |r| runs.push(r)).unwrap());
    assert_eq!(runs.len(), 1);
    assert_eq!((runs[0].begin, runs[0].end), (0, 2));
    assert!(runs[0].incomplete);
}

#[test]
fn a_full_sample_queue_does_not_publish_a_metadata_only_block() {
    let (mut tx, mut rx) = playback_ingress(3, 2, 1, 2).unwrap();
    let mut meter = HostPlaybackMeter::new(1, 1, ChannelLayout::mono());
    assert!(tx.push(&[0.1; 2], block(false, 0, 2)));
    assert!(!tx.push(&[0.9], block(true, 0, 1)));
    assert_eq!(tx.receipts.slots(), 2);
    assert!(rx.consume_next(&mut meter, |_| {}).unwrap());
    assert!(!rx.consume_next(&mut meter, |_| {}).unwrap());
    assert!(tx.push(&[], block(false, 0, 0)));
    assert!(rx.consume_next(&mut meter, |_| {}).unwrap());
}

#[test]
fn rejected_capture_and_playing_without_pcm_never_finalize_as_complete() {
    for rejected in [false, true] {
        let (mut tx, mut rx) = playback_ingress(4, 4, 1, 4).unwrap();
        let mut meter = HostPlaybackMeter::new(1, 1, ChannelLayout::mono());
        let mut runs = Vec::new();
        assert!(tx.observe_callback(block(false, 0, 128), CallbackAdmission::NoPcm));
        assert!(tx.observe_callback(block(true, 10, 2), CallbackAdmission::Pcm(&[0.1; 2])));
        let accepted = tx.observe_callback(
            block(true, 12, 2),
            if rejected {
                CallbackAdmission::Rejected
            } else {
                CallbackAdmission::NoPcm
            },
        );
        assert_eq!(accepted, !rejected);
        assert!(tx.observe_callback(block(false, 0, 128), CallbackAdmission::NoPcm));
        while rx.consume_next(&mut meter, |r| runs.push(r)).unwrap() {}
        assert_eq!(runs.len(), 1);
        assert_eq!((runs[0].begin, runs[0].end), (0, 4));
        assert!(runs[0].incomplete);
    }
}

#[test]
fn native_callback_rejects_malformed_codes_and_short_pcm_without_orphan_samples() {
    let (mut tx, mut rx) = playback_ingress(5, 8, 1, 4).unwrap();
    let mut meter = HostPlaybackMeter::new(1, 1, ChannelLayout::mono());
    let native = NativeHostObservation {
        project_frame: 10,
        frames: 2,
        sample_rate: 48_000,
        transport: 2,
        position_valid: 1,
        offline: 0,
    };
    let stop = NativeHostObservation {
        transport: 1,
        position_valid: 0,
        ..native
    };
    assert!(tx.observe_native_callback(native, 2, &[0.1; 2]));
    assert!(!tx.observe_native_callback(
        NativeHostObservation {
            project_frame: 12,
            ..native
        },
        2,
        &[0.4]
    ));
    assert!(!tx.observe_native_callback(
        NativeHostObservation {
            project_frame: 14,
            ..native
        },
        99,
        &[]
    ));
    assert!(tx.observe_native_callback(stop, 0, &[]));
    assert_eq!(tx.pcm.slots(), 6, "rejected callbacks left no PCM");
    let mut runs = Vec::new();
    while rx.consume_next(&mut meter, |r| runs.push(r)).unwrap() {}
    assert_eq!(runs.len(), 1);
    assert!(runs[0].incomplete);
}

#[test]
fn prepared_playback_ingress_rejects_partial_receipts_and_joins_before_prepare_again() {
    use std::sync::{Arc, Mutex};
    let finalized = Arc::new(Mutex::new(Vec::new()));
    let playing = NativeHostObservation {
        project_frame: 10,
        frames: 2,
        sample_rate: 48_000,
        transport: 2,
        position_valid: 1,
        offline: 0,
    };
    let stopped = NativeHostObservation {
        frames: 0,
        transport: 1,
        position_valid: 0,
        ..playing
    };
    for epoch in 1..=2 {
        let recorded = Arc::clone(&finalized);
        let mut owner = PreparedPlaybackIngress::prepare(
            8,
            8,
            1,
            epoch,
            ChannelLayout::mono(),
            4,
            move |run| {
                recorded.lock().unwrap().push((
                    epoch,
                    run.begin,
                    run.end,
                    run.measured_frames,
                    run.incomplete,
                ));
            },
        )
        .unwrap();
        let observations = [
            owner.observe_native_callback(stopped, 0, &[]),
            owner.observe_native_callback(playing, 2, &[0.2, 0.2]),
            owner.observe_native_callback(
                NativeHostObservation {
                    project_frame: 12,
                    ..playing
                },
                2,
                &[0.7],
            ),
            owner.observe_native_callback(stopped, 0, &[]),
        ];
        assert_eq!(observations, [true, true, false, true]);
        owner.release().unwrap().unwrap();
        assert_eq!(
            *finalized.lock().unwrap(),
            (1..=epoch).map(|n| (n, 0, 4, 2, true)).collect::<Vec<_>>()
        );
    }
}

#[test]
fn finished_owner_rejects_callbacks_and_release_preserves_the_worker_error() {
    use std::{
        sync::{atomic::AtomicBool, Arc},
        thread,
        time::{Duration, Instant},
    };
    let (tx, _rx) = playback_ingress(5, 8, 1, 4).unwrap();
    let worker = thread::spawn(|| Err(InputError::Misaligned));
    let deadline = Instant::now() + Duration::from_secs(30);
    while !worker.is_finished() {
        assert!(Instant::now() < deadline);
        thread::yield_now();
    }
    let mut owner = PreparedPlaybackIngress {
        tx,
        close: Arc::new(AtomicBool::new(false)),
        worker: Some(worker),
    };
    let native = NativeHostObservation {
        project_frame: 10,
        frames: 2,
        sample_rate: 48_000,
        transport: 2,
        position_valid: 1,
        offline: 0,
    };
    let free_samples = owner.tx.pcm.slots();
    assert!(!owner.observe_native_callback(native, 2, &[0.1; 2]));
    assert_eq!(owner.tx.pcm.slots(), free_samples);
    assert!(matches!(owner.release(), Ok(Err(InputError::Misaligned))));
}
