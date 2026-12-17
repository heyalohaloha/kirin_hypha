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
                Some(SharpInput {
                    absolute: true,
                    mode: 0,
                    channels: p.channels,
                    rate: p.sample_rate,
                    aperture: p.aperture_samples,
                    endpoint: p.presentation_end_samples,
                    epoch: p.state_epoch_samples,
                    generation: Some(p.generation),
                    values: [p.sharpness, p.lufs_m, p.true_peak],
                })
            })
            .flatten();
        engine.watch_share.observe_time_sharp(data);
    }));
}
