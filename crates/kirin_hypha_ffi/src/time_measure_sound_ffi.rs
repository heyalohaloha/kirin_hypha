//! C05 POST-only SOUND snapshot, sharing the TIME authority boundary.
use super::*;
use crate::measure_display_ffi::{
    measure_sound_view, KirinMeasureDisplayOwner, SoundHost, SoundViewUnavailable,
};
use kirin_measure::{measure_export::Wrapper, meter_delta_history::SoundPairPoint};
use std::ffi::{c_char, CStr};

const MAX_POINTS: usize = 64;
const UNAVAILABLE: u8 = 0;
const NO_PAIR: u8 = 1;
const NO_ALIGNED_LOUDNESS: u8 = 2;
const READY: u8 = 3;

#[repr(C)]
#[derive(Clone, Copy, Default)]
pub struct KirinMeasureSoundPoint {
    seconds_before_cutoff: f64,
    pre_lufs_m: f64,
    post_lufs_m: f64,
    delta_lu: f64,
}
#[repr(C)]
pub struct KirinMeasureSoundView {
    count: u32,
    points: [KirinMeasureSoundPoint; MAX_POINTS],
}

fn read(
    engine: &KirinHyphaEngine,
) -> Result<(KirinMeasureSoundView, TimeComparisonView, SoundPairPoint), u8> {
    let before = authority(engine).ok_or(UNAVAILABLE)?;
    if before.role != Some(PluginDataRole::Post) || before.signal != 1 || before.audition_active {
        return Err(UNAVAILABLE);
    }
    if !before.pair.selection_intent {
        return Err(NO_PAIR);
    }
    if before.pair.exact.is_none() {
        return Err(NO_ALIGNED_LOUDNESS);
    }
    let session = engine.meter_session.as_ref().ok_or(UNAVAILABLE)?;
    let session = session.try_lock().map_err(|_| UNAVAILABLE)?;
    let span = session.time_source_span();
    let snapshot = session.snapshot();
    let local = session
        .time_raw_latest()
        .cloned()
        .ok_or(NO_ALIGNED_LOUDNESS)?;
    drop(session);
    let cutoff = snapshot.observed_frames;
    if span.channels != 2
        || span.sample_rate == 0
        || span.token != before.span_token
        || snapshot.state != MeterSessionState::Active
        || local.wire.span != span
        || local.wire.observed != cutoff
        || !local.wire.window_proven(0)
        || local.wire.values[0].is_none()
    {
        return Err(NO_ALIGNED_LOUDNESS);
    }
    let exchange = engine.meter_delta_history.as_ref().ok_or(UNAVAILABLE)?;
    let view = exchange
        .time_comparison(MeterHistoryResolution::Hz10, cutoff, cutoff, 0)
        .ok_or(UNAVAILABLE)?
        .map_err(|_| UNAVAILABLE)?
        // Selection exists; the exact binding or its current span has not reached TIME yet.
        .ok_or(NO_ALIGNED_LOUDNESS)?;
    if !comparison_matches(&view, &before, span)
        || !current::same_live_axis(&view, span, Some(&local))
    {
        return Err(NO_ALIGNED_LOUDNESS);
    }
    let paired = measure_sound_view(exchange, &view, cutoff).map_err(|failed| match failed {
        SoundViewUnavailable::AuthorityUnavailable => UNAVAILABLE,
        SoundViewUnavailable::NoAlignedLoudness => NO_ALIGNED_LOUDNESS,
    })?;
    let mut frame = KirinMeasureSoundView {
        count: 0,
        points: [KirinMeasureSoundPoint::default(); MAX_POINTS],
    };
    for (slot, point) in frame.points.iter_mut().zip(paired.iter()) {
        let distance = cutoff
            .checked_sub(point.observed)
            .ok_or(NO_ALIGNED_LOUDNESS)?;
        *slot = KirinMeasureSoundPoint {
            seconds_before_cutoff: distance as f64 / f64::from(span.sample_rate),
            pre_lufs_m: point.pre_lufs_m,
            post_lufs_m: point.post_lufs_m,
            delta_lu: point.delta_lu,
        };
        frame.count += 1;
    }
    // A retained alignment endpoint is not a current SOUND view if
    // the observation clock stopped while the input still reports active.
    // PRE stopped/bypassed after the frame was read also refuses (Astra 12-13 A-5); contention skips.
    let pre_stopped = engine.poll_delta().is_none_or(|delta| {
        matches!(
            delta.mode,
            kirin_measure::DeltaMode::Bypassed | kirin_measure::DeltaMode::PreInactive
        )
    });
    if authority(engine).as_ref() != Some(&before)
        || pre_stopped
        || crate::observatory_progress::stalled_meter(engine, &snapshot, before.signal)
        || frame.count == 0
    {
        return Err(UNAVAILABLE);
    }
    Ok((frame, view, *paired.last().ok_or(NO_ALIGNED_LOUDNESS)?))
}

fn read_presentation(
    engine: &KirinHyphaEngine,
) -> Result<(KirinMeasureSoundView, TimeComparisonView, SoundPairPoint), (u8, u8)> {
    let before = presentation_authority(engine).map_err(|status| (UNAVAILABLE, status))?;
    if before.role != Some(PluginDataRole::Post) || before.signal != 1 || before.audition_active {
        return Err((UNAVAILABLE, 2));
    }
    if !before.pair.selection_intent {
        return Err((NO_PAIR, 0));
    }
    if before.pair.exact.is_none() {
        return Err((NO_ALIGNED_LOUDNESS, 0));
    }
    let session = engine.meter_session.as_ref().ok_or((UNAVAILABLE, 2))?;
    let session = session.try_lock().map_err(|e| match e {
        std::sync::TryLockError::WouldBlock => (UNAVAILABLE, 1),
        std::sync::TryLockError::Poisoned(_) => (UNAVAILABLE, 2),
    })?;
    let span = session.time_source_span();
    let snapshot = session.snapshot();
    let local = session
        .time_raw_latest()
        .cloned()
        .ok_or((NO_ALIGNED_LOUDNESS, 0))?;
    drop(session);
    let cutoff = snapshot.observed_frames;
    if span.channels != 2
        || span.sample_rate == 0
        || span.token != before.span_token
        || snapshot.state != MeterSessionState::Active
        || local.wire.span != span
        || local.wire.observed != cutoff
        || !local.wire.window_proven(0)
        || local.wire.values[0].is_none()
    {
        return Err((NO_ALIGNED_LOUDNESS, 0));
    }
    let exchange = engine
        .meter_delta_history
        .as_ref()
        .ok_or((UNAVAILABLE, 2))?;
    let view = exchange
        .time_comparison_presentation(MeterHistoryResolution::Hz10, cutoff, cutoff, 0)
        .map_err(|busy| (UNAVAILABLE, if busy { 1 } else { 2 }))?
        .map_err(|_| (UNAVAILABLE, 3))?
        // Selection exists; the exact binding or its current span has not reached TIME yet.
        .ok_or((NO_ALIGNED_LOUDNESS, 0))?;
    if !comparison_matches(&view, &before, span)
        || !current::same_live_axis(&view, span, Some(&local))
    {
        return Err((NO_ALIGNED_LOUDNESS, 0));
    }
    let paired = exchange
        .paired_sound_window_presentation(&view, cutoff)
        .map_err(|busy| (UNAVAILABLE, if busy { 1 } else { 2 }))?
        .ok_or((UNAVAILABLE, 2))?;
    if paired.is_empty() {
        return Err((NO_ALIGNED_LOUDNESS, 0));
    }
    let mut frame = KirinMeasureSoundView {
        count: 0,
        points: [KirinMeasureSoundPoint::default(); MAX_POINTS],
    };
    for (slot, point) in frame.points.iter_mut().zip(paired.iter()) {
        let distance = cutoff
            .checked_sub(point.observed)
            .ok_or((NO_ALIGNED_LOUDNESS, 0))?;
        *slot = KirinMeasureSoundPoint {
            seconds_before_cutoff: distance as f64 / f64::from(span.sample_rate),
            pre_lufs_m: point.pre_lufs_m,
            post_lufs_m: point.post_lufs_m,
            delta_lu: point.delta_lu,
        };
        frame.count += 1;
    }
    // A retained alignment endpoint is not a current SOUND view if
    // the observation clock stopped while the input still reports active.
    // PRE stopped/bypassed after the frame was read also refuses (Astra 12-13 A-5); contention skips.
    let delta = engine
        .delta_result
        .try_lock()
        .map_err(|e| (UNAVAILABLE, presentation_lock(e)))?;
    let pre_stopped = matches!(
        delta.mode,
        kirin_measure::DeltaMode::Bypassed | kirin_measure::DeltaMode::PreInactive
    );
    drop(delta);
    if presentation_authority(engine).map_err(|status| (UNAVAILABLE, status))? != before
        || pre_stopped
        || crate::observatory_progress::stalled_meter(engine, &snapshot, before.signal)
        || frame.count == 0
    {
        return Err((UNAVAILABLE, 2));
    }
    Ok((frame, view, *paired.last().ok_or((NO_ALIGNED_LOUDNESS, 0))?))
}

/// UI only. On any status other than READY the view is unchanged.
/// # Safety
/// Handle is live; the output is aligned and writable for the specified view.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_poll_measure_sound(
    handle: *const KirinHyphaEngine,
    out_size: usize,
    out: *mut KirinMeasureSoundView,
) -> u8 {
    catch_unwind(AssertUnwindSafe(|| unsafe {
        kirin_hypha_poll_measure_sound_result(
            handle,
            out_size,
            out,
            std::ptr::null_mut(),
            std::ptr::null_mut(),
        )
    }))
    .unwrap_or(UNAVAILABLE)
}

#[repr(C)]
pub struct KirinMeasureSoundHost {
    version: *const c_char,
    daw: *const c_char,
    wrapper: u32,
    buffer_frames: u32,
    sample_rate: u32,
    accepted: u32,
}

/// # Safety
/// Same as poll_measure_sound. Optional owner and host are exclusive message-thread
/// borrows. Non-null strings must be terminated UTF-8 and live until return.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_poll_measure_sound_result(
    handle: *const KirinHyphaEngine,
    out_size: usize,
    out: *mut KirinMeasureSoundView,
    owner: *mut KirinMeasureDisplayOwner,
    host: *mut KirinMeasureSoundHost,
) -> u8 {
    catch_unwind(AssertUnwindSafe(|| {
        let host = unsafe { host.as_mut() };
        if let Some(info) = host.as_deref() {
            if info.version.is_null() || info.daw.is_null() {
                return UNAVAILABLE;
            }
        }
        if handle.is_null()
            || out.is_null()
            || out_size != std::mem::size_of::<KirinMeasureSoundView>()
            || !(out as usize).is_multiple_of(std::mem::align_of::<KirinMeasureSoundView>())
        {
            return UNAVAILABLE;
        }
        match read(unsafe { &*handle }) {
            Ok((frame, view, last)) => {
                if let (Some(owner), Some(info)) = (unsafe { owner.as_mut() }, host) {
                    info.accepted = 0;
                    let wrapper = match info.wrapper {
                        1 => Some(Wrapper::Au),
                        2 => Some(Wrapper::Vst3),
                        3 => Some(Wrapper::Aax),
                        _ => None,
                    };
                    if let Some(wrapper) =
                        wrapper.filter(|_| info.sample_rate == view.post_span.sample_rate)
                    {
                        let metadata = SoundHost {
                            wrapper,
                            buffer_frames: info.buffer_frames,
                            version: unsafe { CStr::from_ptr(info.version) }
                                .to_str()
                                .unwrap_or_default(),
                            daw: unsafe { CStr::from_ptr(info.daw) }
                                .to_str()
                                .unwrap_or_default(),
                        };
                        info.accepted =
                            u32::from(owner.observe_sound(&view, last, metadata).is_some());
                    }
                }
                unsafe { out.write(frame) };
                READY
            }
            Err(status) => status,
        }
    }))
    .unwrap_or(UNAVAILABLE)
}

/// Typed UI-only read with independent SOUND state. No new result on BUSY.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_poll_measure_sound_result_typed(
    handle: *const KirinHyphaEngine,
    out_size: usize,
    out: *mut KirinMeasureSoundView,
    owner: *mut KirinMeasureDisplayOwner,
    host: *mut KirinMeasureSoundHost,
    state_out: *mut u8,
) -> u8 {
    catch_unwind(AssertUnwindSafe(|| {
        let host = unsafe { host.as_mut() };
        if let Some(info) = host.as_deref() {
            if info.version.is_null() || info.daw.is_null() {
                return 3;
            }
        }
        if state_out.is_null()
            || out.is_null()
            || out_size != std::mem::size_of::<KirinMeasureSoundView>()
            || !(out as usize).is_multiple_of(std::mem::align_of::<KirinMeasureSoundView>())
        {
            return 3;
        }
        if handle.is_null() {
            return 2;
        }
        match read_presentation(unsafe { &*handle }) {
            Ok((frame, view, last)) => {
                if let (Some(owner), Some(info)) = (unsafe { owner.as_mut() }, host) {
                    info.accepted = 0;
                    let wrapper = match info.wrapper {
                        1 => Some(Wrapper::Au),
                        2 => Some(Wrapper::Vst3),
                        3 => Some(Wrapper::Aax),
                        _ => None,
                    };
                    if let Some(wrapper) =
                        wrapper.filter(|_| info.sample_rate == view.post_span.sample_rate)
                    {
                        let metadata = SoundHost {
                            wrapper,
                            buffer_frames: info.buffer_frames,
                            version: unsafe { CStr::from_ptr(info.version) }
                                .to_str()
                                .unwrap_or_default(),
                            daw: unsafe { CStr::from_ptr(info.daw) }
                                .to_str()
                                .unwrap_or_default(),
                        };
                        info.accepted =
                            u32::from(owner.observe_sound(&view, last, metadata).is_some());
                    }
                }
                unsafe { out.write(frame) };
                unsafe { state_out.write(READY) };
                0
            }
            Err((state, status)) => {
                if status == 0 {
                    unsafe { state_out.write(state) };
                }
                status
            }
        }
    }))
    .unwrap_or(2)
}
