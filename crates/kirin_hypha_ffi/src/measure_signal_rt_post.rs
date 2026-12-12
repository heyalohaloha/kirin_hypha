//! Prepared SIGNAL POST callback kernel: acquire after exact admission, and
//! never treat owner revocation as proof that test audio has drained.
use super::SignalAudioPort;
use crate::measure_display_ffi::post_capture::{PostIngress, PostObservedBlock};
use kirin_measure::{
    measure_probe_gate::{
        qualification::{ApprovedProbeRoute, ProbeCallbackFormat, ProbePrecision},
        ProbeRunBinding,
    },
    measure_probe_post_mute::{PostMute, PostMuteStatus, PostOutputReceipt},
};
use std::sync::Arc;

pub struct PreparedSignalPost {
    admission: Arc<ApprovedProbeRoute>,
    binding: ProbeRunBinding,
    ingress: PostIngress,
    mute: PostMute,
    begun: bool,
}

impl PreparedSignalPost {
    /// Construct off RT for this admitted callback and a single worker ingress.
    pub fn prepare(
        admission: Arc<ApprovedProbeRoute>,
        binding: ProbeRunBinding,
        observed: ProbeCallbackFormat,
        ingress: PostIngress,
    ) -> Option<Self> {
        if !admission.admits_post(binding.trial().route, observed) || !ingress.belongs_to(binding) {
            return None;
        }
        Some(Self {
            admission,
            binding,
            ingress,
            mute: PostMute::default(),
            begun: false,
        })
    }
}

/// POST takes original input only after physically clearing the same output.
/// It does not run if no command exists and rejects a wrong representation.
pub fn apply_post_block(
    port: &mut SignalAudioPort<PreparedSignalPost>,
    observed: ProbeCallbackFormat,
    block: PostObservedBlock<'_>,
    output_reserved_elsewhere: bool,
    output: &mut [&mut [f32]],
) -> (PostOutputReceipt, bool) {
    let passive = PostOutputReceipt {
        status: PostMuteStatus::PassThrough,
        ready: None,
    };
    let Some((command, live)) = port.current_for_post_drain() else {
        return (passive, false);
    };
    let route = command.binding.trial().route;
    let valid = live
        && !output_reserved_elsewhere
        && command.admission.admits_post(route, observed)
        && block.binding == command.binding
        && block.route == Some(route)
        && block.sample_rate_hz == Some(observed.format.rate_hz)
        && block.frames == observed.format.callback_frames
        && block.channels == usize::from(observed.format.channels)
        && observed.format.precision == ProbePrecision::Float
        && block.callback_ns.is_some_and(|ns| ns != 0)
        && block
            .clock
            .is_some_and(|clock| clock.end(block.frames).is_some())
        && output.len() == block.channels
        && output
            .iter()
            .all(|channel| channel.len() == block.frames as usize)
        && block.input.len() == block.frames as usize * block.channels;
    if !valid {
        if !command.begun {
            port.finish_block();
            return (passive, false);
        }
        command.ingress.cancel();
        command.mute.hold_without_release(route);
        let receipt = command.mute.clear_output(
            output,
            block.frames,
            block.sample_rate_hz,
            block.route,
            None,
        );
        if receipt.status == PostMuteStatus::PassThrough {
            port.finish_block();
        }
        return (receipt, false);
    }
    if !command.begun {
        if !command
            .mute
            .begin_qualified(&command.admission, route, observed)
        {
            port.finish_block();
            return (passive, false);
        }
        command.begun = true;
    }
    command
        .ingress
        .observe_muted_callback(&mut command.mute, output, block)
}
