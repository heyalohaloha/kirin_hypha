//! C05 POST-only SOUND snapshot, sharing the TIME authority boundary.
use super::*;
use crate::measure_display_ffi::{measure_sound_view, SoundViewUnavailable};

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

fn read(engine: &KirinHyphaEngine) -> Result<KirinMeasureSoundView, u8> {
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
    if authority(engine).as_ref() != Some(&before)
        || crate::observatory_progress::stalled_meter(engine, &snapshot, before.signal)
        || frame.count == 0
    {
        return Err(UNAVAILABLE);
    }
    Ok(frame)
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
    catch_unwind(AssertUnwindSafe(|| {
        if handle.is_null()
            || out.is_null()
            || out_size != std::mem::size_of::<KirinMeasureSoundView>()
            || !(out as usize).is_multiple_of(std::mem::align_of::<KirinMeasureSoundView>())
        {
            return UNAVAILABLE;
        }
        match read(unsafe { &*handle }) {
            Ok(view) => {
                unsafe { out.write(view) };
                READY
            }
            Err(status) => status,
        }
    }))
    .unwrap_or(UNAVAILABLE)
}
