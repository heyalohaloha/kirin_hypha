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

const MAX_FRAMES: usize = 65_536;
const RECEIPTS: usize = 32;
const BLOCKS_OF_PCM: usize = 8;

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
        let max_samples = max_frames as usize * layout.channel_count();
        let summary = Arc::new(Mutex::new(PlaybackIngressSummary::default()));
        let worker_summary = Arc::clone(&summary);
        let owner = PreparedPlaybackIngress::prepare(
            RECEIPTS,
            max_samples * BLOCKS_OF_PCM,
            source,
            epoch,
            layout,
            max_frames as usize,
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
    .unwrap_or(ptr::null_mut())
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
}
