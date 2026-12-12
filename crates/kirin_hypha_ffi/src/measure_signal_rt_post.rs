//! Prepared SIGNAL POST callback kernel: acquire after exact admission, and
//! never treat owner revocation as proof that test audio has drained.
use super::{pre::SignalPreStopped, SignalAudioPort};
use crate::measure_display_ffi::post_capture::{PostIngress, PostObservedBlock};
use kirin_measure::{
    measure_probe_gate::{
        qualification::{ApprovedProbeRoute, ProbeCallbackFormat, ProbePrecision},
        ProbeRunBinding,
    },
    measure_probe_post_mute::{PostMute, PostMuteStatus, PostOutputReceipt},
};
use std::sync::{
    atomic::{AtomicBool, Ordering},
    Arc,
};

struct StopSignals {
    pre_stopped: AtomicBool,
    quiet_release: AtomicBool,
}

pub struct SignalPostStopControl {
    binding: ProbeRunBinding,
    signals: Arc<StopSignals>,
}

impl SignalPostStopControl {
    /// Non-RT, only after the PRE callback acknowledged this same trial.
    pub fn note_pre_stopped(&self, stopped: SignalPreStopped) -> Result<(), SignalPreStopped> {
        if !stopped.matches(self.binding) {
            return Err(stopped);
        }
        self.signals.pre_stopped.store(true, Ordering::Release);
        Ok(())
    }

    /// The explicit user release is tentative: a new exact, still-muted
    /// POST callback must itself confirm that the tail is quiet.
    pub fn request_quiet_release(&self) -> bool {
        if !self.signals.pre_stopped.load(Ordering::Acquire) {
            return false;
        }
        !self.signals.quiet_release.swap(true, Ordering::AcqRel)
    }
}

pub struct PreparedSignalPost {
    admission: Arc<ApprovedProbeRoute>,
    binding: ProbeRunBinding,
    ingress: PostIngress,
    mute: PostMute,
    signals: Arc<StopSignals>,
    stopping: bool,
    begun: bool,
}

impl PreparedSignalPost {
    /// Construct off RT for this admitted callback and a single worker ingress.
    pub fn prepare(
        admission: Arc<ApprovedProbeRoute>,
        binding: ProbeRunBinding,
        observed: ProbeCallbackFormat,
        ingress: PostIngress,
    ) -> Option<(Self, SignalPostStopControl)> {
        if !admission.admits_post(binding.trial().route, observed) || !ingress.belongs_to(binding) {
            return None;
        }
        let signals = Arc::new(StopSignals {
            pre_stopped: AtomicBool::new(false),
            quiet_release: AtomicBool::new(false),
        });
        let control = SignalPostStopControl {
            binding,
            signals: Arc::clone(&signals),
        };
        Some((
            Self {
                admission,
                binding,
                ingress,
                mute: PostMute::default(),
                signals,
                stopping: false,
                begun: false,
            },
            control,
        ))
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
    let matching = !output_reserved_elsewhere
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
    if command.signals.pre_stopped.load(Ordering::Acquire) {
        if !command.begun {
            port.finish_block();
            return (passive, false);
        }
        if !command.stopping {
            command.stopping = true;
            command.mute.pre_stopped(route, None);
        }
        if command.signals.quiet_release.swap(false, Ordering::AcqRel) && matching {
            command.mute.request_quiet_tail_release(route);
        }
        let receipt = command.mute.clear_output(
            output,
            block.frames,
            matching.then_some(observed.format.rate_hz),
            matching.then_some(route),
            None,
        );
        if receipt.status == PostMuteStatus::PassThrough {
            port.finish_block();
        }
        return (receipt, false);
    }
    if !live || !matching {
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
