//! Only the exact frames already used by the SHARP screen or needle are projected.
use super::*;
use kirin_measure::watch_link::{SharpInput, SharpNeedle};

#[repr(C)]
pub struct KirinWatchSharpNeedleV1 {
    reference_revision: u64,
    cue_zero_acum: f64,
    needle_delta_acum: f64,
}

/// # Safety
/// Non-null inputs point to the current, readable ABI packet and a synchronized live engine.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_time_sharp(
    handle: *mut KirinHyphaEngine,
    paired: *const KirinPerceptualView,
    absolute: *const KirinAbsoluteView,
    needle: *const KirinWatchSharpNeedleV1,
    needle_mode: bool,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| unsafe {
        kirin_hypha_watch_time_sharp_in_run(handle, paired, absolute, needle, needle_mode, 0)
    }));
}

/// # Safety
/// Same packet and engine requirements as kirin_hypha_watch_time_sharp.
/// The serial identifies the displayed absolute frame or an empty run awaiting a frame.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_time_sharp_in_run(
    handle: *mut KirinHyphaEngine,
    paired: *const KirinPerceptualView,
    absolute: *const KirinAbsoluteView,
    needle: *const KirinWatchSharpNeedleV1,
    needle_mode: bool,
    run: u32,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return;
        };
        let live = engine.heartbeat_live() && !engine.is_recording();
        if needle_mode {
            let view = if live {
                unsafe { needle.as_ref() }
            } else {
                None
            };
            let data = view.map(|p| SharpNeedle {
                reference_revision: p.reference_revision,
                cue_zero_acum: p.cue_zero_acum,
                needle_delta_acum: p
                    .needle_delta_acum
                    .is_finite()
                    .then_some(p.needle_delta_acum),
            });
            engine.watch_share.observe_sharp_needle(data);
            return;
        }
        let data = live
            .then(|| {
                if let Some(p) = (unsafe { paired.as_ref() })
                    .filter(|p| p.status == KIRIN_SPECTRUM_ACTIVE && p.has_data == 1)
                {
                    return Some(SharpInput {
                        absolute: false,
                        mode: p.channel_mode,
                        channels: p.channels,
                        rate: p.sample_rate,
                        aperture: p.aperture_samples,
                        endpoint: p.presentation_end_samples,
                        epoch: p.state_epoch_samples,
                        generation: None,
                        values: [p.pre_sharpness, p.post_sharpness, p.delta_sharpness],
                    });
                }
                let p = (unsafe { absolute.as_ref() })
                    .filter(|p| p.status == KIRIN_SPECTRUM_ACTIVE && p.has_data == 1)?;
                Some(absolute_input(p))
            })
            .flatten();
        engine
            .watch_share
            .observe_time_sharp_in_run(data, if live { run } else { 0 });
    }));
}

fn absolute_input(p: &KirinAbsoluteView) -> SharpInput {
    SharpInput {
        absolute: true,
        mode: 0,
        channels: p.channels,
        rate: p.sample_rate,
        aperture: p.aperture_samples,
        endpoint: p.presentation_end_samples,
        epoch: p.state_epoch_samples,
        generation: Some(p.generation),
        values: [p.sharpness, p.lufs_m, p.true_peak],
    }
}

/// # Safety
/// The live UI owner supplies the exact displayed point and its poll timing.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_watch_sharp_handoff(
    handle: *mut KirinHyphaEngine,
    absolute: *const KirinAbsoluteView,
    run: u32,
    timing: KirinAbsoluteHandoff,
) {
    let _ = catch_unwind(AssertUnwindSafe(|| {
        let Some(engine) = (unsafe { handle.as_ref() }) else {
            return;
        };
        let Some(p) = (unsafe { absolute.as_ref() }) else {
            return;
        };
        if run == 0
            || timing.waiting_run == 0
            || !(1..0x8000_0000).contains(&timing.waiting_run.wrapping_sub(run))
            || !(0.0..700.0).contains(&timing.age_ms)
            || p.status != KIRIN_SPECTRUM_ACTIVE
            || p.has_data != 1
            || !engine.heartbeat_live()
            || engine.is_recording()
        {
            return;
        }
        let age = std::time::Duration::from_secs_f64(timing.age_ms / 1000.0);
        if let Some(at) = std::time::Instant::now().checked_sub(age) {
            engine.watch_share.observe_time_sharp_at(
                Some(absolute_input(p)),
                run,
                at,
                Some(timing.waiting_run),
            );
        }
    }));
}
