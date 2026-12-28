//! Internal shell handoff. One producer; lifecycle calls are non-RT.
use kirin_measure::{
    channel_layout::ChannelLayout, playback_host_observation::NativeHostObservation,
    playback_run_ingress::PreparedPlaybackIngress,
};
use std::{
    panic::{catch_unwind, AssertUnwindSafe},
    ptr, slice,
    sync::{Arc, Mutex},
};

// Keep in sync with hypha::kOversizeHeadroomFrames, covered at the FFI boundary.
const MAX_FRAMES: usize = 262_144;
const RECEIPTS: usize = 32;
// The receipt ring stores metadata only; the PCM ring is one shared stream.
const BLOCKS_OF_PCM: usize = 8;

fn capture_geometry(declared_frames: usize, channels: usize) -> (usize, usize) {
    let ring_frames = (declared_frames * BLOCKS_OF_PCM).max(MAX_FRAMES);
    (MAX_FRAMES * channels, ring_frames * channels)
}

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct PlaybackIngressSummary {
    pub finalized: u64,
    pub incomplete: u64,
    pub last_begin: u64,
    pub last_end: u64,
}

pub struct PlaybackIngressHandle {
    owner: PreparedPlaybackIngress,
    summary: Arc<Mutex<PlaybackIngressSummary>>,
    max_samples: usize,
}

#[no_mangle]
pub extern "C" fn kirin_playback_ingress_prepare(
    source: u64,
    epoch: u64,
    channels: u32,
    max_frames: u32,
) -> *mut PlaybackIngressHandle {
    catch_unwind(|| {
        if source == 0 || epoch == 0 || !(1..=MAX_FRAMES).contains(&(max_frames as usize)) {
            return ptr::null_mut();
        }
        let Some(layout) = ChannelLayout::mono_or_stereo_by_count(channels as usize) else {
            return ptr::null_mut();
        };
        let (max_samples, ring_samples) =
            capture_geometry(max_frames as usize, layout.channel_count());
        let summary = Arc::new(Mutex::new(PlaybackIngressSummary::default()));
        let worker_summary = Arc::clone(&summary);
        let owner = PreparedPlaybackIngress::prepare(
            RECEIPTS,
            ring_samples,
            source,
            epoch,
            layout,
            MAX_FRAMES,
            move |run| {
                // Only the non-RT worker writes. The caller reads after join.
                let mut out = worker_summary.lock().unwrap();
                out.finalized = out.finalized.saturating_add(1);
                out.incomplete = out.incomplete.saturating_add(u64::from(run.incomplete));
                out.last_begin = run.begin;
                out.last_end = run.end;
            },
        );
        owner.map_or(ptr::null_mut(), |owner| {
            Box::into_raw(Box::new(PlaybackIngressHandle {
                owner,
                summary,
                max_samples,
            }))
        })
    })
    .unwrap_or(std::ptr::null_mut())
}

/// # Safety
/// Only the sole producer can call this with a live handle. The input is
/// readable for `samples` floats during this call, never retained. Release
/// and reprepare must wait until the producer is quiescent.
#[no_mangle]
pub unsafe extern "C" fn kirin_playback_ingress_observe(
    handle: *mut PlaybackIngressHandle,
    observation: NativeHostObservation,
    admission: u8,
    pcm: *const f32,
    samples: usize,
) -> bool {
    catch_unwind(AssertUnwindSafe(|| {
        let Some(handle) = (unsafe { handle.as_mut() }) else {
            return false;
        };
        if samples > handle.max_samples || (samples != 0 && pcm.is_null()) {
            return handle.owner.observe_native_callback(observation, 1, &[]);
        }
        let pcm = if samples == 0 {
            &[]
        } else {
            unsafe { slice::from_raw_parts(pcm, samples) }
        };
        handle
            .owner
            .observe_native_callback(observation, admission, pcm)
    }))
    .unwrap_or(false)
}

/// # Safety
/// The caller owns the handle and has stopped all callbacks. A non-null
/// output points to one writable summary. This consumes the handle even if
/// the worker failed. Never call on the audio thread.
#[no_mangle]
pub unsafe extern "C" fn kirin_playback_ingress_release(
    handle: *mut PlaybackIngressHandle,
    output: *mut PlaybackIngressSummary,
) -> bool {
    catch_unwind(AssertUnwindSafe(|| {
        if handle.is_null() {
            return false;
        }
        let PlaybackIngressHandle { owner, summary, .. } = *unsafe { Box::from_raw(handle) };
        let ok = matches!(owner.release(), Ok(Ok(())));
        if !output.is_null() {
            let summary = *summary.lock().unwrap_or_else(|e| e.into_inner());
            unsafe { output.write(summary) };
        }
        ok
    }))
    .unwrap_or(false)
}

/// # Safety
/// Non-RT and exclusive. A non-null slot stores either null or the live
/// handle owned by the caller; it must not be accessed by active callbacks.
#[no_mangle]
pub unsafe extern "C" fn kirin_playback_ingress_prepare_slot(
    slot: *mut *mut PlaybackIngressHandle,
    source: u64,
    epoch: u64,
    channels: u32,
    max_frames: u32,
) -> bool {
    catch_unwind(AssertUnwindSafe(|| {
        let Some(slot) = (unsafe { slot.as_mut() }) else {
            return false;
        };
        if !slot.is_null() {
            return false; // The caller must explicitly release the old epoch.
        }
        *slot = kirin_playback_ingress_prepare(source, epoch, channels, max_frames);
        !slot.is_null()
    }))
    .unwrap_or(false)
}

/// # Safety
/// Non-RT and exclusive, after all callbacks quiesce. Non-null output is a
/// writable summary. Clears the slot before draining so release is idempotent.
#[no_mangle]
pub unsafe extern "C" fn kirin_playback_ingress_release_slot(
    slot: *mut *mut PlaybackIngressHandle,
    output: *mut PlaybackIngressSummary,
) -> bool {
    catch_unwind(AssertUnwindSafe(|| {
        let Some(slot) = (unsafe { slot.as_mut() }) else {
            return false;
        };
        let owner = std::mem::replace(slot, ptr::null_mut());
        unsafe { kirin_playback_ingress_release(owner, output) }
    }))
    .unwrap_or(false)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn playback_ingress_ffi_drains_partial_runs_and_starts_a_new_epoch() {
        let playing = NativeHostObservation {
            project_frame: 100,
            frames: 2,
            sample_rate: 48_000,
            transport: 2,
            position_valid: 1,
            offline: 0,
        };
        let stop = NativeHostObservation {
            frames: 0,
            transport: 1,
            position_valid: 0,
            ..playing
        };
        let samples = [0.2; 2];
        for epoch in 1..=2 {
            let h = kirin_playback_ingress_prepare(1, epoch, 1, 2);
            assert!(!h.is_null());
            let mut summary = PlaybackIngressSummary::default();
            unsafe {
                assert!(kirin_playback_ingress_observe(
                    h,
                    playing,
                    2,
                    samples.as_ptr(),
                    2
                ));
                assert!(!kirin_playback_ingress_observe(
                    h,
                    playing,
                    2,
                    ptr::null(),
                    2
                ));
                assert!(kirin_playback_ingress_observe(h, stop, 0, ptr::null(), 0));
                assert!(kirin_playback_ingress_release(h, &mut summary));
            }
            assert_eq!(
                (summary.finalized, summary.incomplete, summary.last_begin),
                (1, 1, 0)
            );
            assert!(summary.last_end >= 2);
        }
        assert!(kirin_playback_ingress_prepare(1, 1, 0, 2).is_null());
        assert!(kirin_playback_ingress_prepare(1, 1, 2, u32::MAX).is_null());
    }

    #[test]
    fn playback_ingress_ffi_shared_pcm_ring_keeps_depth_and_headroom() {
        assert_eq!(capture_geometry(512, 2), (524_288, 524_288));
        assert_eq!(capture_geometry(32_768, 2), (524_288, 524_288));
        assert_eq!(capture_geometry(65_536, 2), (524_288, 1_048_576));

        use kirin_measure::playback_run_ingress::playback_ingress;
        const DECLARED: usize = 32_768;
        let (_, ring_samples) = capture_geometry(DECLARED, 1);
        let mut declared = playing_observation();
        declared.frames = DECLARED as u32;
        let mut largest = declared;
        largest.frames = MAX_FRAMES as u32;
        let (mut tx, _rx) = playback_ingress(RECEIPTS, ring_samples, 1, MAX_FRAMES).unwrap();
        let samples = vec![0.2; DECLARED];
        assert!((0..BLOCKS_OF_PCM).all(|_| tx.observe_native_callback(declared, 2, &samples)));
        assert!(!tx.observe_native_callback(declared, 2, &samples));
        let (mut tx, _rx) = playback_ingress(RECEIPTS, ring_samples, 1, MAX_FRAMES).unwrap();
        assert!(tx.observe_native_callback(declared, 2, &samples));
        assert!(!tx.observe_native_callback(largest, 2, &vec![0.3; MAX_FRAMES]));
        // A rejected maximum-size transfer must not consume any sample space.
        assert!((1..BLOCKS_OF_PCM).all(|_| tx.observe_native_callback(declared, 2, &samples)));
        let (mut tx, _rx) = playback_ingress(RECEIPTS, ring_samples, 1, MAX_FRAMES).unwrap();
        assert!(tx.observe_native_callback(largest, 2, &vec![0.4; MAX_FRAMES]));
    }

    fn playing_observation() -> NativeHostObservation {
        NativeHostObservation {
            project_frame: 100,
            frames: 2,
            sample_rate: 48_000,
            transport: 2,
            position_valid: 1,
            offline: 0,
        }
    }

    #[test]
    fn playback_ingress_ffi_null_and_repeat_lifecycle_leave_the_slot_safe() {
        let mut slot = ptr::null_mut();
        let mut untouched = PlaybackIngressSummary {
            finalized: 99,
            ..Default::default()
        };
        unsafe {
            assert!(!kirin_playback_ingress_prepare_slot(
                ptr::null_mut(),
                1,
                1,
                1,
                2
            ));
            assert!(!kirin_playback_ingress_observe(
                slot,
                playing_observation(),
                0,
                ptr::null(),
                0
            ));
            assert!(!kirin_playback_ingress_release_slot(
                &mut slot,
                &mut untouched
            ));
            assert_eq!(untouched.finalized, 99);
            assert!(kirin_playback_ingress_prepare_slot(&mut slot, 1, 1, 1, 2));
            let first = slot;
            assert!(!kirin_playback_ingress_prepare_slot(&mut slot, 1, 2, 1, 2));
            assert_eq!(slot, first);
            assert!(kirin_playback_ingress_release_slot(
                &mut slot,
                &mut untouched
            ));
            assert!(slot.is_null());
            assert_eq!(untouched.finalized, 0);
            assert!(!kirin_playback_ingress_release_slot(
                &mut slot,
                &mut untouched
            ));
            assert!(!kirin_playback_ingress_prepare_slot(&mut slot, 1, 2, 3, 2));
            assert!(slot.is_null());
            assert!(kirin_playback_ingress_prepare_slot(&mut slot, 1, 2, 2, 2));
            assert!(kirin_playback_ingress_release_slot(
                &mut slot,
                ptr::null_mut()
            ));
        }
    }

    #[test]
    fn playback_ingress_ffi_rejects_bad_geometry_and_malformed_observations() {
        let h = kirin_playback_ingress_prepare(1, 1, 2, 2);
        assert!(!h.is_null());
        let pcm = [0.2; 4];
        let playing = playing_observation();
        unsafe {
            assert!(!kirin_playback_ingress_observe(
                h,
                playing,
                2,
                ptr::null(),
                4
            ));
            assert!(!kirin_playback_ingress_observe(
                h,
                playing,
                2,
                ptr::null(),
                0
            ));
            // Two stereo frames require four samples. Neither the mono-sized
            // payload nor a three-sample partial payload may pass.
            for count in [1, 2, 3] {
                assert!(!kirin_playback_ingress_observe(
                    h,
                    playing,
                    2,
                    pcm.as_ptr(),
                    count
                ));
            }
            assert!(!kirin_playback_ingress_observe(
                h,
                playing,
                2,
                pcm.as_ptr(),
                usize::MAX
            ));
            assert!(!kirin_playback_ingress_observe(
                h,
                playing,
                0,
                pcm.as_ptr(),
                4
            ));
            assert!(!kirin_playback_ingress_observe(
                h,
                playing,
                99,
                pcm.as_ptr(),
                4
            ));
            for bad in [
                NativeHostObservation {
                    transport: 3,
                    ..playing
                },
                NativeHostObservation {
                    position_valid: 2,
                    ..playing
                },
                NativeHostObservation {
                    offline: 2,
                    ..playing
                },
                NativeHostObservation {
                    sample_rate: 0,
                    ..playing
                },
            ] {
                assert!(!kirin_playback_ingress_observe(h, bad, 2, pcm.as_ptr(), 4));
            }
            let stop = NativeHostObservation {
                transport: 1,
                frames: 0,
                ..playing
            };
            assert!(kirin_playback_ingress_observe(h, stop, 0, ptr::null(), 0));
            assert!(kirin_playback_ingress_release(h, ptr::null_mut()));
        }
    }
}

#[cfg(test)]
mod headroom_contract {
    use super::*;

    #[test]
    fn native_block_limit_matches_shell_headroom() {
        assert!(kirin_playback_ingress_prepare(1, 1, 2, 262_145).is_null());
        let mut handle = ptr::null_mut();
        assert!(unsafe { kirin_playback_ingress_prepare_slot(&mut handle, 1, 1, 2, 262_144) });
        assert!(!handle.is_null());
        assert!(unsafe { kirin_playback_ingress_release_slot(&mut handle, ptr::null_mut()) });
        assert!(handle.is_null());
    }
}
