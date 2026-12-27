use super::*;
use kirin_measure::watch_playback_pass::w5::{
    ingress::{W5MeterReceipt, W5QueuedReceipt},
    WatchCommit,
};
use std::ffi::c_void;

type Flush = unsafe extern "C" fn(*mut c_void);
type Supply = unsafe extern "C" fn(*mut c_void, *const W5MeterReceipt) -> bool;
type Run = unsafe extern "C" fn(*mut c_void, AcceptedWatchRange, Flush, Supply, *mut c_void);

struct WatchFinish<'a, 'pcm> {
    commit: &'a mut WatchCommit<'pcm>,
    evidence: Option<&'a mut rtrb::Producer<W5QueuedReceipt>>,
    range: AcceptedWatchRange,
    channels: u32,
    released: bool,
    attempted: bool,
}

#[derive(Clone, Copy)]
pub(super) struct W5Continuation {
    pub(super) id: u64,
    run: Run,
    ctx: *mut c_void,
}

unsafe extern "C" fn flush(ctx: *mut c_void) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        // Only the synchronous single-threaded invocation below can hold this pointer.
        let finish = unsafe { &mut *ctx.cast::<WatchFinish<'_, '_>>() };
        finish.released = true;
        finish.commit.publish();
    }));
}

unsafe extern "C" fn supply(ctx: *mut c_void, receipt: *const W5MeterReceipt) -> bool {
    catch_unwind(AssertUnwindSafe(|| {
        // Both pointers are borrowed only for the one synchronous producer invocation.
        let Some(receipt) = (unsafe { receipt.as_ref() }) else {
            return false;
        };
        let finish = unsafe { &mut *ctx.cast::<WatchFinish<'_, '_>>() };
        if finish.released || finish.attempted {
            return false;
        }
        finish.attempted = true;
        W5QueuedReceipt::new(finish.range, *receipt, finish.channels)
            .zip(finish.evidence.as_mut())
            .is_some_and(|(receipt, lane)| lane.push(receipt).is_ok())
    }))
    .unwrap_or(false)
}

impl W5Continuation {
    pub(super) fn finish(
        self,
        commit: &mut WatchCommit<'_>,
        range: AcceptedWatchRange,
        channels: u32,
        evidence: Option<&mut rtrb::Producer<W5QueuedReceipt>>,
    ) {
        let mut finish = WatchFinish {
            commit,
            evidence,
            range,
            channels,
            released: false,
            attempted: false,
        };
        unsafe {
            (self.run)(
                self.ctx,
                range,
                flush,
                supply,
                std::ptr::from_mut(&mut finish).cast(),
            )
        };
    }
}

/// # Safety
/// As for push_samples. The callback is synchronous, must never unwind or reenter
/// capture, and must not retain the release function or its argument after return.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_push_w5(
    handle: *mut KirinHyphaEngine,
    samples: *const f32,
    frames: usize,
    channels: u32,
    id: u64,
    run: Option<Run>,
    ctx: *mut c_void,
) -> bool {
    catch_unwind(AssertUnwindSafe(|| {
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return false;
        };
        if frames == 0
            || frames > MAX_AUDIO_BLOCK_FRAMES
            || !(1..=2).contains(&channels)
            || samples.is_null()
            || !samples.is_aligned()
            || id == 0
            || run.is_none()
        {
            // A rejected W5 invocation cannot lend its descriptor to the
            // next ordinary PCM push, even when no callback was supplied.
            engine.pending_capture_valid.store(false, Ordering::Release);
            engine.pending_record_valid.store(false, Ordering::Release);
            return false;
        }
        let Some(run) = run else {
            return false;
        };
        let audio = unsafe { std::slice::from_raw_parts(samples, frames * channels as usize) };
        engine.push_audio_with_watch(audio, channels, Some(W5Continuation { id, ctx, run }))
    }))
    .unwrap_or(false)
}

#[cfg(test)]
#[test]
fn w5_ffi_receipt_and_pcm_share_one_reservation() {
    struct Probe {
        rx: rtrb::Consumer<f32>,
        entered: bool,
        observed: Option<(usize, usize, AcceptedWatchRange)>,
    }
    unsafe extern "C" fn observe(
        ctx: *mut c_void,
        range: AcceptedWatchRange,
        release: Flush,
        _supply: Supply,
        cookie: *mut c_void,
    ) {
        let _ = catch_unwind(AssertUnwindSafe(|| {
            let probe = unsafe { &mut *ctx.cast::<Probe>() };
            probe.entered = true;
            let before = probe.rx.slots();
            unsafe { release(cookie) };
            probe.observed = Some((before, probe.rx.slots(), range));
        }));
    }
    let engine = KirinHyphaEngine::new(48000, crate::channel_abi::ChannelLayout::stereo());
    let (tx, rx) = rtrb::RingBuffer::new(4);
    engine.producer_handoff.publish_from_watchdog(tx);
    let mut probe = Probe {
        rx,
        entered: false,
        observed: None,
    };
    let pcm = [1.0, -0.0, 0.25, -0.75];
    let handle = std::ptr::from_ref(&engine).cast_mut();
    for (id, expected) in [(8, true), (9, false)] {
        engine.note_capture_window(true, 2 * id as i64, 2, CaptureClockSource::ProjectTimeline);
        probe.entered = false;
        probe.observed = None;
        assert_eq!(
            unsafe {
                kirin_hypha_push_w5(
                    handle,
                    pcm.as_ptr(),
                    2,
                    2,
                    id,
                    Some(observe),
                    std::ptr::from_mut(&mut probe).cast(),
                )
            },
            expected
        );
        assert_eq!(probe.entered, expected);
        if expected {
            let (before, after, range) = probe.observed.unwrap();
            assert_eq!((before, after, range.callback_id), (0, 4, 8));
            assert_eq!(
                (range.ring_incarnation, range.first_sample, range.end_sample),
                (2, 0, 4)
            );
            assert_ne!(range.capture_epoch, 0);
        } else {
            assert!(probe.observed.is_none());
        }
    }
    for value in pcm {
        assert_eq!(probe.rx.pop().unwrap().to_bits(), value.to_bits());
    }
}

#[cfg(test)]
#[test]
fn w5_post_release_rejects_stale_receipt_but_commits_original_pcm() {
    use crate::pair_snapshot_ffi::kirin_hypha_w5_admits;
    use kirin_measure::watch_playback_pass::w5::W5Binding;

    struct Post {
        engine: *const KirinHyphaEngine,
        selection: W5Binding,
        checked: u64,
        receipt: Option<u64>,
    }
    unsafe extern "C" fn finish(
        ctx: *mut c_void,
        range: AcceptedWatchRange,
        release: Flush,
        _supply: Supply,
        cookie: *mut c_void,
    ) {
        let _ = catch_unwind(AssertUnwindSafe(|| {
            let post = unsafe { &mut *ctx.cast::<Post>() };
            let binding = &post.selection;
            let [a, b] = binding.pre_owner;
            post.receipt =
                unsafe { kirin_hypha_w5_admits(post.engine, binding, binding, a, b, 24) }
                    .then_some(range.callback_id);
            unsafe { release(cookie) };
            post.checked = range.callback_id;
        }));
    }

    let engine = KirinHyphaEngine::new(48000, crate::channel_abi::ChannelLayout::stereo());
    let pre = kirin_measure::LatchedPre {
        name: "mix".into(),
        instance_id: "pre".into(),
        project_dir: "project".into(),
        pre_json: "project/pre/pre.json".into(),
        daw_session_id: None,
        host_process_id: None,
        readiness: kirin_measure::LatchedPreReadiness::Confirmed,
    };
    let revision = engine
        .pair_binding
        .replace_exact("mix".into(), pre)
        .generation;
    let handle = std::ptr::from_ref(&engine);
    let mut post = Post {
        engine: handle,
        selection: W5Binding {
            host_incarnation: [1, 2],
            binding_revision: revision,
            pre_owner: [3, 4],
            post_owner: [5, 6],
            claim: 7,
            rate: 48000,
            channels: 2,
            pre_floor: 23,
        },
        checked: 0,
        receipt: None,
    };
    let (tx, mut rx) = rtrb::RingBuffer::new(4);
    engine.producer_handoff.publish_from_watchdog(tx);
    let pcm = [1.0, -0.0, 0.25, -0.75];
    for (id, expected_receipt) in [(1, Some(1)), (2, None)] {
        if id == 2 {
            assert!(engine.pair_binding.release_if_current("mix", revision));
        }
        engine.note_capture_window(true, 2 * id as i64, 2, CaptureClockSource::ProjectTimeline);
        assert!(unsafe {
            kirin_hypha_push_w5(
                handle.cast_mut(),
                pcm.as_ptr(),
                2,
                2,
                id,
                Some(finish),
                std::ptr::from_mut(&mut post).cast(),
            )
        });
        assert_eq!((post.checked, post.receipt), (id, expected_receipt));
        for value in pcm {
            assert_eq!(rx.pop().unwrap().to_bits(), value.to_bits());
        }
        assert!(rx.pop().is_err());
    }
}

#[cfg(test)]
#[test]
fn w5_ffi_sideband_publication_precedes_pcm_and_only_succeeds_once() {
    struct Probe {
        pcm: rtrb::Consumer<f32>,
        receipts: rtrb::Consumer<W5QueuedReceipt>,
        accepted: bool,
    }
    unsafe extern "C" fn drive(
        context: *mut c_void,
        _: AcceptedWatchRange,
        release: Flush,
        supply: Supply,
        cookie: *mut c_void,
    ) {
        let _ = catch_unwind(AssertUnwindSafe(|| {
            let probe = unsafe { &mut *context.cast::<Probe>() };
            let evidence = W5MeterReceipt {
                pre_owner: [2, 3],
                pre_run: 1,
                local_run: 1,
                clock_revision: 1,
                format_generation: 1,
                rate: 48_000,
                channels: 2,
                ..W5MeterReceipt::default()
            };
            assert_eq!(probe.pcm.slots(), 0);
            assert!(unsafe { supply(cookie, &evidence) });
            assert_eq!(probe.receipts.slots(), 1);
            assert!(!unsafe { supply(cookie, &evidence) });
            assert_eq!(probe.pcm.slots(), 0);
            unsafe { release(cookie) };
            assert_eq!(probe.pcm.slots(), 4);
            assert!(!unsafe { supply(cookie, &evidence) });
            probe.accepted = true;
        }));
    }
    let (mut tx, pcm) = rtrb::RingBuffer::new(4);
    let (mut evidence, receipts) = rtrb::RingBuffer::new(2);
    let mut probe = Probe {
        pcm,
        receipts,
        accepted: false,
    };
    let continuation = W5Continuation {
        id: 1,
        run: drive,
        ctx: std::ptr::from_mut(&mut probe).cast(),
    };
    let samples = [1.0_f32, -0.0, 0.5, -0.25];
    assert!(with_watch_reservation(&mut tx, &samples, |commit| {
        continuation.finish(
            commit,
            AcceptedWatchRange {
                ring_incarnation: 1,
                first_sample: 0,
                end_sample: 4,
                capture_epoch: 1,
                callback_id: 1,
            },
            2,
            Some(&mut evidence),
        );
    }));
    assert!(probe.accepted);
    assert!(probe.receipts.pop().is_ok() && probe.receipts.pop().is_err());
    for sample in samples {
        assert_eq!(probe.pcm.pop().unwrap().to_bits(), sample.to_bits());
    }
}

/// Non-audio, local C-view facts only.
///
/// # Safety
/// The handle is serialized against retirement; non-null values with len 37
/// point to 37 aligned, readable doubles.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_set_reference_compare(
    handle: *mut KirinHyphaEngine,
    revision: u64,
    scope: u8,
    level: u8,
    values: *const f64,
    len: usize,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return;
        };
        let value = if revision != 0 && !values.is_null() && len == 37 {
            let input = unsafe { &*values.cast::<[f64; 37]>() };
            kirin_measure::watch_link::ReferenceCompare::new(revision, scope, level, input)
        } else {
            None
        };
        engine.watch_share.set_reference_compare(value);
    }));
}

#[cfg(test)]
#[test]
fn n1748_invalid_w5_call_does_not_lend_staged_clock() {
    unsafe extern "C" fn unused(
        ctx: *mut c_void,
        _: AcceptedWatchRange,
        _: Flush,
        _: Supply,
        _: *mut c_void,
    ) {
        // The unwind gate reads every C entry in this file, test stubs included.
        let _ = catch_unwind(AssertUnwindSafe(|| {
            if let Some(called) = unsafe { ctx.cast::<std::sync::atomic::AtomicBool>().as_ref() } {
                called.store(true, Ordering::Relaxed);
            }
        }));
    }
    let engine = KirinHyphaEngine::new(48_000, crate::channel_abi::ChannelLayout::stereo());
    let handle = std::ptr::from_ref(&engine).cast_mut();
    let pcm = [0.25_f32, -0.25];
    let before = engine.heartbeat.load(Ordering::Relaxed);
    let called = std::sync::atomic::AtomicBool::new(false);
    let ctx = std::ptr::from_ref(&called).cast_mut().cast();
    for (samples, frames, channels, id, run) in [
        (pcm.as_ptr(), 1, 2, 1, None),
        (std::ptr::null(), 1, 2, 1, Some(unused as Run)),
        (pcm.as_ptr(), 0, 2, 1, Some(unused as Run)),
        (pcm.as_ptr(), 1, 0, 1, Some(unused as Run)),
        (pcm.as_ptr(), 1, 2, 0, Some(unused as Run)),
    ] {
        engine.pending_capture_valid.store(true, Ordering::Release);
        engine.pending_record_valid.store(true, Ordering::Release);
        assert!(!unsafe { kirin_hypha_push_w5(handle, samples, frames, channels, id, run, ctx) });
        assert!(!called.load(Ordering::Relaxed));
        assert!(!engine.pending_capture_valid.load(Ordering::Acquire));
        assert!(!engine.pending_record_valid.load(Ordering::Acquire));
        assert_eq!(engine.heartbeat.load(Ordering::Relaxed), before);
    }
}
