//! C ABI boundary for one ordinary interleaved audio callback.
use super::*;

/// interleaved f32 サンプルを供給（Audio Thread 単独・RT-safe）。
///
/// # Safety
/// `handle` は有効なハンドル。`interleaved` は `num_frames * num_channels` 個の f32 を指す
/// （`num_frames == 0` のときは null 可＝keepalive）。非空ブロックの null・0 チャンネル・
/// 算術上不成立の寸法は参照せずに拒否する。成立する非 null 入力は上記の有効領域が必須。Audio Thread 専用。
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_push_samples(
    handle: *mut KirinHyphaEngine,
    interleaved: *const f32,
    num_frames: usize,
    num_channels: u32,
) -> bool {
    // panic 捕捉時は no-op（Audio Thread / 音声素通しに影響させない）。
    catch_unwind(AssertUnwindSafe(|| {
        if handle.is_null() {
            return false;
        }
        let engine = unsafe { &*handle };
        if num_frames == 0 {
            // A genuine empty callback alone advances the heartbeat.
            return engine.push_samples_transaction(&[], num_channels);
        }
        let Some(len) = num_frames.checked_mul(num_channels as usize).filter(|len| {
            *len != 0
                && *len <= isize::MAX as usize / std::mem::size_of::<f32>()
                && !interleaved.is_null()
                && interleaved.is_aligned()
        }) else {
            // No slice exists for this geometry. Invalidate staged facts without
            // turning the malformed block into a synthetic keepalive.
            engine.pending_capture_valid.store(false, Ordering::Release);
            engine.pending_record_valid.store(false, Ordering::Release);
            return false;
        };
        let slice = unsafe { std::slice::from_raw_parts(interleaved, len) };
        engine.push_samples_transaction(slice, num_channels)
    }))
    .unwrap_or(false)
}

#[cfg(test)]
#[test]
fn malformed_nonempty_pcm_is_not_a_zero_frame_heartbeat() {
    let engine = KirinHyphaEngine::new(48000, crate::channel_abi::ChannelLayout::stereo());
    let handle = std::ptr::from_ref(&engine).cast_mut();
    let marker = [0.5f32; 2];
    let before = engine.heartbeat.load(Ordering::Relaxed);
    for (channels, pcm) in [(2, std::ptr::null()), (0, marker.as_ptr())] {
        engine.pending_capture_valid.store(true, Ordering::Release);
        engine.pending_record_valid.store(true, Ordering::Release);
        assert!(!unsafe { kirin_hypha_push_samples(handle, pcm, 1, channels) });
        assert!(!engine.pending_capture_valid.load(Ordering::Acquire));
        assert!(!engine.pending_record_valid.load(Ordering::Acquire));
        assert_eq!(engine.heartbeat.load(Ordering::Relaxed), before);
    }
    assert!(!unsafe { kirin_hypha_push_samples(handle, std::ptr::null(), 0, 2) });
    assert_eq!(engine.heartbeat.load(Ordering::Relaxed), before + 1);
}

#[cfg(test)]
#[test]
fn n894_pcm_ingress_recovery_preserves_whole_watch_blocks() {
    use kirin_measure::CaptureClockSource;
    let engine = KirinHyphaEngine::new(48_000, crate::channel_abi::ChannelLayout::stereo());
    let handle = std::ptr::from_ref(&engine).cast_mut();
    let (tx, mut rx) = rtrb::RingBuffer::new(32);
    engine.producer_handoff.publish_from_watchdog(tx);
    let first = [0.25_f32, -0.0, 0.5, -0.75];
    let last = [-0.375_f32, 0.125, 0.0, -0.125];

    let stage = |position, frames, rendered| {
        engine.note_capture_window(true, position, frames, CaptureClockSource::ProjectTimeline);
        engine.stage_record_block(RecordTakeBlock {
            generation: 0,
            recording: false,
            rendered,
            playing: true,
            offline: false,
            position_valid: true,
            position_samples: position,
            num_frames: frames,
            clock_start_samples: 0,
            clock_end_samples: None,
        });
    };
    stage(100, 2, false);
    assert!(unsafe { kirin_hypha_push_samples(handle, first.as_ptr(), 2, 2) });
    let before = engine.heartbeat.load(Ordering::Relaxed);
    assert_eq!(rx.slots(), 4);
    assert_eq!(engine.record_take_tracker.captured_frames_total(), 2);

    for (data, frames, channels) in [
        (std::ptr::null(), 1, 2),
        (last.as_ptr(), 1, 0),
        (last.as_ptr(), usize::MAX, 2),
    ] {
        stage(102, 1, true);
        assert!(!unsafe { kirin_hypha_push_samples(handle, data, frames, channels) });
        assert_eq!(engine.heartbeat.load(Ordering::Relaxed), before);
        assert!(!engine.pending_capture_valid.load(Ordering::Acquire));
        assert!(!engine.pending_record_valid.load(Ordering::Acquire));
        assert_eq!(rx.slots(), 4);
        assert_eq!(engine.record_take_tracker.captured_frames_total(), 2);
    }

    // A valid buffer without a fresh descriptor cannot borrow the rejected block's clock.
    assert!(!unsafe { kirin_hypha_push_samples(handle, last.as_ptr(), 1, 2) });
    assert_eq!(engine.heartbeat.load(Ordering::Relaxed), before + 1);
    assert_eq!(rx.slots(), 4);

    // Ordinary 0-frame ingress is still liveness, not fake PCM. A zero-channel
    // heartbeat signals only this callback; it still cannot match the stereo layout.
    for (channels, increment) in [(2, 2), (0, 3)] {
        stage(102, 0, false);
        assert!(!unsafe { kirin_hypha_push_samples(handle, std::ptr::null(), 0, channels) });
        assert_eq!(engine.heartbeat.load(Ordering::Relaxed), before + increment);
        assert_eq!(rx.slots(), 4);
        assert!(!engine.pending_capture_valid.load(Ordering::Acquire));
        assert!(!engine.pending_record_valid.load(Ordering::Acquire));
    }

    stage(102, 2, false);
    assert!(unsafe { kirin_hypha_push_samples(handle, last.as_ptr(), 2, 2) });
    assert_eq!(engine.record_take_tracker.captured_frames_total(), 4);
    for sample in first.into_iter().chain(last) {
        assert_eq!(rx.pop().unwrap().to_bits(), sample.to_bits());
    }
    assert_eq!(rx.slots(), 0);
}

#[cfg(test)]
#[test]
fn ordinary_record_survives_empty_callbacks_and_stops_once() {
    let engine = KirinHyphaEngine::new(48_000, crate::channel_abi::ChannelLayout::stereo());
    let handle = std::ptr::from_ref(&engine).cast_mut();
    engine.set_license(1);
    assert!(!engine.enter_record());
    engine.set_license(0);
    assert!(engine.enter_record());
    let generation = engine.record_sm.generation();
    let heartbeat = engine.heartbeat.load(Ordering::Relaxed);
    let first = engine.record_take_tracker.captured_frames_total();
    assert!(!unsafe { kirin_hypha_push_samples(handle, std::ptr::null(), 0, 2) });
    assert_eq!(engine.heartbeat.load(Ordering::Relaxed), heartbeat + 1);
    assert_eq!(engine.record_take_tracker.captured_frames_total(), first);
    assert!(engine.is_recording());

    let pcm = [-0.0_f32, 0.5, -0.25, 0.0];
    let original = pcm.map(f32::to_bits);
    engine.note_capture_window(true, 0, 2, CaptureClockSource::ProjectTimeline);
    assert!(unsafe { kirin_hypha_push_samples(handle, pcm.as_ptr(), 2, 2) });
    assert_eq!(pcm.map(f32::to_bits), original);
    assert_eq!(
        engine.record_take_tracker.captured_frames_total(),
        first + 2
    );
    engine.set_signal_state(2);
    assert!(engine.is_recording());
    assert_eq!(engine.record_sm.generation(), generation);
    engine.exit_record();
    engine.exit_record();
    assert!(!engine.is_recording());
}

#[cfg(test)]
#[test]
fn n1762_variable_host_blocks_preserve_f32_wire_bits() {
    use kirin_measure::CaptureClockSource;
    for rate in [44100, 48000, 88200, 96000, 176400, 192000] {
        for channels in [1u32, 2] {
            let layout = if channels == 1 {
                crate::channel_abi::ChannelLayout::mono()
            } else {
                crate::channel_abi::ChannelLayout::stereo()
            };
            let engine = KirinHyphaEngine::new(rate, layout);
            let handle = std::ptr::from_ref(&engine).cast_mut();
            let (tx, mut rx) = rtrb::RingBuffer::new(8192);
            engine.producer_handoff.publish_from_watchdog(tx);
            let mut position = 0i64;
            for frames in [1usize, 17, 64, 512, 4096, 17, 1] {
                let pcm: Vec<f32> = (0..frames * channels as usize)
                    .map(|i| {
                        if i % 17 == 0 {
                            -0.0
                        } else if i % 5 == 0 {
                            10.0f32.powf(-16.0)
                        } else {
                            ((i % 31) as f32 - 15.0) / 64.0
                        }
                    })
                    .collect();
                engine.note_capture_window(
                    true,
                    position,
                    frames as u64,
                    CaptureClockSource::ProjectTimeline,
                );
                assert!(unsafe {
                    kirin_hypha_push_samples(handle, pcm.as_ptr(), frames, channels)
                });
                for value in pcm {
                    assert_eq!(rx.pop().unwrap().to_bits(), value.to_bits());
                }
                assert_eq!(rx.slots(), 0);
                position += frames as i64;
            }
            assert_eq!(
                engine.record_take_tracker.captured_frames_total(),
                position as u64
            );
        }
    }
}

#[cfg(test)]
#[test]
fn watch_ingress_keeps_every_bit_across_the_ring_end_and_drops_a_full_block_whole() {
    let engine = KirinHyphaEngine::new(48_000, crate::channel_abi::ChannelLayout::stereo());
    let handle = std::ptr::from_ref(&engine).cast_mut();
    let (tx, mut rx) = rtrb::RingBuffer::new(6);
    engine.producer_handoff.publish_from_watchdog(tx);
    let push = |data: &[f32; 4], position| {
        engine.note_capture_window(
            true,
            position,
            2,
            kirin_measure::CaptureClockSource::ProjectTimeline,
        );
        unsafe { kirin_hypha_push_samples(handle, data.as_ptr(), 2, 2) }
    };
    let first = [0.25_f32, -0.0, f32::MIN_POSITIVE / 2.0, -0.75];
    let second = [-0.375_f32, 0.125, 1.5, -0.125];
    assert!(push(&first, 0));
    assert!(
        !push(&second, 2),
        "a block that does not fit is dropped whole"
    );
    assert_eq!(rx.slots(), 4);
    for sample in first {
        assert_eq!(rx.pop().unwrap().to_bits(), sample.to_bits());
    }
    assert!(push(&second, 4));
    for sample in second {
        assert_eq!(rx.pop().unwrap().to_bits(), sample.to_bits());
    }
    assert_eq!(rx.slots(), 0);
}
