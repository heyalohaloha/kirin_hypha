use super::*;

#[cfg(test)]
#[path = "analysis_display_ffi_tests.rs"]
mod tests;

/// Additive display-only ABI; existing Spectrum/Sharpness/LIVE and Record layouts stay stable.
#[repr(C)]
#[derive(Clone, Copy)]
pub struct KirinPsbView {
    pub status: u8,
    pub has_data: u8,
    pub is_delta: u8,
    pub channels: u8,
    pub sample_rate: u32,
    pub aperture_samples: u32,
    pub reserved: u32,
    pub presentation_end_samples: i64,
    pub state_epoch_samples: i64,
    /// Absolute fractions, or signed POST-minus-PRE fractions (display as percentage points).
    pub shares: [f64; 20],
}

/// # Safety
/// Live handle under its UI owner; non-null view must be readable at this ABI size.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_spectrum_psb(
    handle: *mut KirinHyphaEngine,
    view: *const KirinPsbView,
    size: usize,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return;
        };
        let row = if size == std::mem::size_of::<KirinPsbView>() {
            unsafe { view.as_ref() }
        } else {
            None
        };
        engine.watch_share.observe_spectrum_psb(
            row.filter(|r| {
                r.status == spectrum_status_to_abi(SpectrumViewStatus::Active)
                    && r.has_data == 1
                    && r.is_delta == 1
                    && r.reserved == 0
            })
            .map(|r| kirin_measure::watch_link::PsbInput {
                rate: r.sample_rate,
                aperture: r.aperture_samples,
                channels: r.channels,
                end: r.presentation_end_samples,
                state_epoch: r.state_epoch_samples,
                shares: r.shares,
            }),
        );
    }));
}

fn to_c_psb(snapshot: SpectrumViewSnapshot) -> KirinPsbView {
    use kirin_measure::phase_d::display::valid_shares;
    let mut out = KirinPsbView {
        status: spectrum_status_to_abi(snapshot.status),
        has_data: 0,
        is_delta: u8::from(snapshot.analysis_mode == AnalysisViewMode::Perceptual),
        channels: snapshot.channels,
        sample_rate: 0,
        aperture_samples: 0,
        reserved: 0,
        presentation_end_samples: 0,
        state_epoch_samples: 0,
        shares: [f64::NAN; 20],
    };
    if snapshot.analysis_mode == AnalysisViewMode::Absolute
        && snapshot.status == SpectrumViewStatus::WarmingUp
        && snapshot.absolute_timeline.newest().is_none()
    {
        out.reserved = snapshot.absolute_timeline.run_id;
    }
    if snapshot.status != SpectrumViewStatus::Active {
        return out;
    }
    if snapshot.analysis_mode == AnalysisViewMode::Absolute {
        if let Some(frame) = snapshot.absolute_timeline.newest() {
            if let Some(shares) = frame.psb.filter(valid_shares) {
                out.has_data = 1;
                out.reserved = snapshot.absolute_timeline.run_id;
                out.shares = shares;
                out.sample_rate = frame.sample_rate;
                out.aperture_samples = frame.aperture_samples;
                out.presentation_end_samples = frame.presentation_end_samples;
                out.state_epoch_samples = frame.state_epoch_samples;
            }
        }
    } else if snapshot.analysis_mode == AnalysisViewMode::Perceptual {
        if let Some(frame) = snapshot.perceptual_difference {
            // Never label an old exact pair with a newly selected channel layout.
            if frame.channel_mode != SpectrumChannelMode::Lr
                || frame.channels != snapshot.channels
                || !matches!(frame.channels, 1 | 2)
            {
                return out;
            }
            if let Some((pre, post)) = frame
                .pre_psb
                .filter(valid_shares)
                .zip(frame.post_psb.filter(valid_shares))
            {
                out.has_data = 1;
                out.shares = std::array::from_fn(|i| post[i] - pre[i]);
                out.sample_rate = frame.sample_rate;
                out.aperture_samples = frame.aperture_samples;
                out.presentation_end_samples = frame.presentation_end_samples;
                out.state_epoch_samples = frame.state_epoch_samples;
            }
        }
    }
    out
}

/// Poll the currently requested absolute/delta PSB observation; never starts a worker.
/// # Safety
/// `handle` must be null or live; `out` must be null or writable for one KirinPsbView.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_poll_psb(
    handle: *mut KirinHyphaEngine,
    out: *mut KirinPsbView,
) -> bool {
    catch_unwind(AssertUnwindSafe(|| {
        if handle.is_null() || out.is_null() {
            return false;
        }
        let Some(snapshot) = (unsafe { &*handle }).spectrum.try_view() else {
            return false;
        };
        unsafe {
            *out = to_c_psb(snapshot);
        }
        true
    }))
    .unwrap_or(false)
}

/// Typed UI read: 0 ready, 1 busy, 2 missing, 3 wrong shape. Output only on ready.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_poll_psb_typed(
    handle: *mut KirinHyphaEngine,
    out_size: u32,
    out: *mut KirinPsbView,
) -> u8 {
    catch_unwind(AssertUnwindSafe(|| {
        if out.is_null() || out_size as usize != std::mem::size_of::<KirinPsbView>() {
            return 3;
        }
        if handle.is_null() {
            return 2;
        }
        let Some(snapshot) = (unsafe { &*handle }).spectrum.try_view() else {
            return 1;
        };
        unsafe {
            *out = to_c_psb(snapshot);
        }
        0
    }))
    .unwrap_or(2)
}

pub(super) fn to_c_perceptual(snapshot: SpectrumViewSnapshot) -> KirinPerceptualView {
    to_c_perceptual_view(&snapshot)
}

fn to_c_perceptual_view(snapshot: &SpectrumViewSnapshot) -> KirinPerceptualView {
    let difference = (snapshot.analysis_mode == AnalysisViewMode::Perceptual)
        .then_some(snapshot.perceptual_difference)
        .flatten();
    let has_data = difference.is_some() as u8;
    let (sample_rate, aperture_samples, pre, post, delta, presentation_end_samples, state_epoch) =
        difference.map_or((0, 0, f64::NAN, f64::NAN, f64::NAN, 0, 0), |difference| {
            (
                difference.sample_rate,
                difference.aperture_samples,
                difference.pre_sharpness,
                difference.post_sharpness,
                difference.delta_sharpness,
                difference.presentation_end_samples,
                difference.state_epoch_samples,
            )
        });
    KirinPerceptualView {
        status: spectrum_status_to_abi(snapshot.status),
        has_data,
        channel_mode: snapshot.channel_mode as u8,
        channels: snapshot.channels,
        sample_rate,
        aperture_samples,
        pre_sharpness: pre,
        post_sharpness: post,
        delta_sharpness: delta,
        presentation_end_samples,
        state_epoch_samples: state_epoch,
    }
}

pub(super) fn empty_c_perceptual() -> KirinPerceptualView {
    KirinPerceptualView {
        status: KIRIN_SPECTRUM_HIDDEN,
        has_data: 0,
        channel_mode: KIRIN_SPECTRUM_CHANNEL_LR,
        channels: 0,
        sample_rate: 0,
        aperture_samples: 0,
        pre_sharpness: f64::NAN,
        post_sharpness: f64::NAN,
        delta_sharpness: f64::NAN,
        presentation_end_samples: 0,
        state_epoch_samples: 0,
    }
}

pub(super) fn to_c_perceptual_batch(snapshot: SpectrumViewSnapshot) -> KirinPerceptualBatch {
    // The latest point is in this same snapshot; cloning it would also
    // duplicate frequency history and owner names unrelated to SHARP.
    let latest = to_c_perceptual_view(&snapshot);
    let mut frames = [empty_c_perceptual(); PERCEPTUAL_DIFFERENCE_TIMELINE_CAPACITY];
    let mut count = 0usize;
    if snapshot.status == SpectrumViewStatus::Active
        && snapshot.analysis_mode == AnalysisViewMode::Perceptual
    {
        for difference in snapshot.perceptual_timeline.frames() {
            frames[count] = KirinPerceptualView {
                status: KIRIN_SPECTRUM_ACTIVE,
                has_data: 1,
                channel_mode: difference.channel_mode as u8,
                channels: difference.channels,
                sample_rate: difference.sample_rate,
                aperture_samples: difference.aperture_samples,
                pre_sharpness: difference.pre_sharpness,
                post_sharpness: difference.post_sharpness,
                delta_sharpness: difference.delta_sharpness,
                presentation_end_samples: difference.presentation_end_samples,
                state_epoch_samples: difference.state_epoch_samples,
            };
            count += 1;
        }
    }
    KirinPerceptualBatch {
        latest,
        count: count as u32,
        reserved: 0,
        frames,
    }
}

pub(super) fn empty_c_absolute() -> KirinAbsoluteView {
    KirinAbsoluteView {
        status: KIRIN_SPECTRUM_HIDDEN,
        has_data: 0,
        channels: 0,
        reserved: 0,
        sample_rate: 0,
        aperture_samples: 0,
        lufs_m: f64::NAN,
        true_peak: f64::NAN,
        sharpness: f64::NAN,
        presentation_end_samples: 0,
        state_epoch_samples: 0,
        generation: 0,
    }
}

pub(super) fn to_c_absolute_batch(snapshot: SpectrumViewSnapshot) -> KirinAbsoluteBatch {
    let mut latest = empty_c_absolute();
    latest.status = spectrum_status_to_abi(snapshot.status);
    latest.channels = snapshot.channels;
    let mut frames = [empty_c_absolute(); ABSOLUTE_TIMELINE_CAPACITY];
    let mut count = 0usize;
    if snapshot.status == SpectrumViewStatus::Active
        && snapshot.analysis_mode == AnalysisViewMode::Absolute
    {
        for frame in snapshot.absolute_timeline.frames() {
            frames[count] = KirinAbsoluteView {
                status: KIRIN_SPECTRUM_ACTIVE,
                has_data: 1,
                channels: frame.channels,
                reserved: 0,
                sample_rate: frame.sample_rate,
                aperture_samples: frame.aperture_samples,
                lufs_m: opt_f64(frame.lufs_m),
                true_peak: opt_f64(frame.true_peak),
                sharpness: opt_f64(frame.sharpness),
                presentation_end_samples: frame.presentation_end_samples,
                state_epoch_samples: frame.state_epoch_samples,
                generation: frame.generation,
            };
            count += 1;
        }
        if count > 0 {
            latest = frames[count - 1];
        }
    }
    KirinAbsoluteBatch {
        latest,
        count: count as u32,
        reserved: snapshot.absolute_timeline.run_id,
        frames,
    }
}

#[path = "watch_time_sharp_ffi.rs"]
mod watch_time_sharp;

#[path = "watch_meter_detail_ffi.rs"]
mod watch_meter_detail;

#[path = "watch_chain_ab_ffi.rs"]
mod watch_chain_ab;

/// Private UI sidecar. The ordinary packets and Watch wire remain unchanged.
#[repr(C)]
pub struct KirinAbsoluteHandoff {
    age_ms: f64,
    waiting_run: u32,
}

/// # Safety
/// The UI owner holds a live engine, a writable timing output, and exactly one
/// correctly sized writable batch or PSB output. The outputs do not overlap.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_poll_run_typed(
    handle: *mut KirinHyphaEngine,
    out_size: u32,
    batch: *mut KirinAbsoluteBatch,
    psb: *mut KirinPsbView,
    timing: *mut KirinAbsoluteHandoff,
    watch_sharp: bool,
) -> u8 {
    catch_unwind(AssertUnwindSafe(|| {
        if timing.is_null()
            || batch.is_null() == psb.is_null()
            || (!batch.is_null() && out_size as usize != std::mem::size_of::<KirinAbsoluteBatch>())
            || (!psb.is_null() && out_size as usize != std::mem::size_of::<KirinPsbView>())
        {
            return 3;
        }
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return 2;
        };
        let Some(snapshot) = engine.spectrum.try_view() else {
            return 1;
        };
        let (age_ms, waiting_run) = snapshot
            .absolute_timeline
            .handoff_age()
            .map_or((0.0, 0), |(age, run)| (age.as_secs_f64() * 1000.0, run));
        // Start the deadline under the same handle access as the successful poll.
        // The later stage call may already be busy, even on this editor tick.
        if watch_sharp
            && !batch.is_null()
            && snapshot.analysis_mode == AnalysisViewMode::Absolute
            && snapshot.status == SpectrumViewStatus::WarmingUp
            && snapshot.absolute_timeline.newest().is_none()
            && engine.heartbeat_live()
            && !engine.is_recording()
        {
            engine
                .watch_share
                .observe_time_sharp_wait(snapshot.absolute_timeline.run_id);
        }
        unsafe {
            *timing = KirinAbsoluteHandoff {
                age_ms,
                waiting_run,
            };
            if !batch.is_null() {
                *batch = to_c_absolute_batch(snapshot);
            } else {
                *psb = to_c_psb(snapshot);
            }
        }
        0
    }))
    .unwrap_or(2)
}
