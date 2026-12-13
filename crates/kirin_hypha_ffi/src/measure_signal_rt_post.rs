//! Prepared SIGNAL POST callback kernel: acquire after exact admission, and
//! never treat owner revocation as proof that test audio has drained.
use super::{
    pre::{SignalExplicitPress, SignalPreStopped},
    SignalAudioPort,
};
use crate::measure_display_ffi::post_capture::{PostIngress, PostObservedBlock};
use kirin_measure::{
    measure_probe_gate::{
        qualification::{ApprovedProbeRoute, ProbeCallbackFormat},
        ProbeMuteRelay, ProbeOutputSample, ProbeRunBinding,
    },
    measure_probe_post_mute::{PostMute, PostMuteStatus, PostOutputReceipt},
};
use std::sync::{
    atomic::{AtomicBool, AtomicU64, AtomicU8, Ordering},
    Arc,
};

const STOP_INTERRUPTED: u8 = 1;
const STOP_AFTER_WAVEFORM: u8 = 2;

struct StopSignals {
    independent_floor: AtomicBool,
    start_requested: AtomicU64,
    pre_stop: AtomicU8,
    quiet_release: AtomicBool,
    // Zero is unknown (explicit quiet release only). MAX means that the
    // product worker is still proving a lag. N+1 encodes a proven N samples.
    measured_delay: AtomicU64,
}

pub struct SignalPostStopControl {
    binding: ProbeRunBinding,
    signals: Arc<StopSignals>,
}

impl SignalPostStopControl {
    pub(super) fn request_floor_before_publication(&self) {
        self.signals.independent_floor.store(true, Ordering::Release);
    }
    pub(super) fn await_product_delay(&self) {
        self.signals.measured_delay.store(u64::MAX, Ordering::Release);
    }

    pub(super) fn finish_product_delay(&self, measured: Option<u32>) {
        let _ = self.signals.measured_delay.compare_exchange(
            u64::MAX, measured.map_or(0, |n| u64::from(n) + 1),
            Ordering::AcqRel, Ordering::Acquire,
        );
    }

    /// Prepare alone and restoring a view do not authorize output suppression.
    pub fn request_capture(&self, press: &SignalExplicitPress) -> bool {
        let Some(sequence) = press.sequence_for(self.binding) else {
            return false;
        };
        self.signals
            .start_requested
            .compare_exchange(0, sequence, Ordering::AcqRel, Ordering::Acquire)
            .is_ok()
    }

    /// Non-RT, only after the PRE callback acknowledged this same trial.
    pub fn note_pre_stopped(&self, stopped: SignalPreStopped) -> Result<(), SignalPreStopped> {
        let Some(completed) = stopped.completion(self.binding) else {
            return Err(stopped);
        };
        let state = if completed {
            STOP_AFTER_WAVEFORM
        } else {
            STOP_INTERRUPTED
        };
        if self
            .signals
            .pre_stop
            .compare_exchange(0, state, Ordering::AcqRel, Ordering::Acquire)
            .is_err()
        {
            return Err(stopped);
        }
        Ok(())
    }

    /// The explicit user release is tentative: a new exact, still-muted
    /// POST callback must itself confirm that the tail is quiet.
    pub fn request_quiet_release(&self) -> bool {
        if self.signals.pre_stop.load(Ordering::Acquire) == 0 {
            return false;
        }
        !self.signals.quiet_release.swap(true, Ordering::AcqRel)
    }
}

pub struct PreparedSignalPost {
    admission: Arc<ApprovedProbeRoute>,
    binding: ProbeRunBinding,
    mute_relay: Arc<ProbeMuteRelay>,
    ingress: PostIngress,
    mute: PostMute,
    signals: Arc<StopSignals>,
    quiet: super::pre::noise::QuietInput,
    stopping: bool,
    begun: bool,
}

impl PreparedSignalPost {
    pub(super) fn floor_for(&self, binding:ProbeRunBinding)->Option<&super::pre::noise::QuietInput>{
        (self.begun && binding==self.binding && self.signals.independent_floor.load(Ordering::Acquire)).then_some(&self.quiet)
    }
    /// Construct off RT for this admitted callback and a single worker ingress.
    pub fn prepare(
        admission: Arc<ApprovedProbeRoute>,
        binding: ProbeRunBinding,
        observed: ProbeCallbackFormat,
        mute_relay: Arc<ProbeMuteRelay>,
        ingress: PostIngress,
    ) -> Option<(Self, SignalPostStopControl)> {
        if !admission.admits_post(binding.trial().route, observed)
            || !mute_relay.matches(binding, observed.format.rate_hz)
            || !ingress.belongs_to(binding)
        {
            return None;
        }
        let signals = Arc::new(StopSignals {
            independent_floor: AtomicBool::new(false),
            start_requested: AtomicU64::new(0),
            pre_stop: AtomicU8::new(0),
            quiet_release: AtomicBool::new(false),
            measured_delay: AtomicU64::new(0),
        });
        let control = SignalPostStopControl {
            binding,
            signals: Arc::clone(&signals),
        };
        Some((
            Self {
                admission,
                binding,
                mute_relay,
                ingress,
                mute: PostMute::default(),
                signals,
                quiet: super::pre::noise::QuietInput::default(),
                stopping: false,
                begun: false,
            },
            control,
        ))
    }
}

/// Even if the native block cannot be mapped to safe slices, the old mute
/// receipt must not authorize any more PRE samples.
pub(super) fn invalidate_post_block(port: &mut SignalAudioPort<PreparedSignalPost>) {
    if let Some((command, _)) = port.current_for_post_drain() {
        command.mute_relay.record_post(command.binding, None);
        command.ingress.cancel();
        if command.begun {
            command
                .mute
                .hold_without_release(command.binding.trial().route);
        } else {
            port.finish_block();
        }
    }
}

/// POST takes original input only after physically clearing the same output.
/// It does not run if no command exists and rejects a wrong representation.
pub fn apply_post_block<Sample: ProbeOutputSample>(
    port: &mut SignalAudioPort<PreparedSignalPost>,
    observed: ProbeCallbackFormat,
    block: PostObservedBlock<'_>,
    output_reserved_elsewhere: bool,
    output: &mut [&mut [Sample]],
) -> (PostOutputReceipt, bool) {
    let passive = PostOutputReceipt {
        status: PostMuteStatus::PassThrough,
        ready: None,
    };
    let Some((command, live)) = port.current_for_post_drain() else {
        return (passive, false);
    };
    let route = command.binding.trial().route;
    let valid_block = !output_reserved_elsewhere
        && block.binding == command.binding
        && block.route == Some(route)
        && block.sample_rate_hz == Some(observed.format.rate_hz)
        && block.frames == observed.format.callback_frames
        && block.channels == usize::from(observed.format.channels)
        && block.callback_ns.is_some_and(|ns| ns != 0)
        && block
            .clock
            .is_some_and(|clock| clock.end(block.frames).is_some())
        && output.len() == block.channels
        && output
            .iter()
            .all(|channel| channel.len() == block.frames as usize)
        && block.input.len() == block.frames as usize * block.channels;
    let matching = valid_block && command.admission.admits_post(route, observed);
    let pre_stop = command.signals.pre_stop.load(Ordering::Acquire);
    if pre_stop != 0 {
        command.mute_relay.record_post(command.binding, None);
        // Normal PRE completion is before the last delayed POST input.
        // Keep collecting the original input until the expected capture seals;
        // PRE must not receive a new permission to emit while waiting for it.
        if pre_stop == STOP_AFTER_WAVEFORM
            && command.begun
            && live
            && matching
            && command.ingress.capture_open()
        {
            let (mut receipt, captured) =
                command
                    .ingress
                    .observe_native_muted_callback(&mut command.mute, output, block);
            receipt.ready = None;
            return (receipt, captured);
        }
        if !command.begun {
            port.finish_block();
            return (passive, false);
        }
        if !command.stopping {
            let proven = pre_stop == STOP_AFTER_WAVEFORM && live && matching;
            let estimate = command.signals.measured_delay.load(Ordering::Acquire);
            if proven && estimate == u64::MAX {
                // No new proof for PRE while waiting. Never expose any tail
                // during the non-RT correlation of the sealed capture.
                let receipt = command.mute.clear_native_output(
                    output, block.frames, Some(observed.format.rate_hz), Some(route), None,
                );
                return (receipt, false);
            }
            let delay = if proven {
                estimate.checked_sub(1).and_then(|n| u32::try_from(n).ok())
            } else {
                None
            };
            command.stopping = true;
            command.mute.pre_stopped(route, delay);
        }
        // An invalidated POST may only consume an explicit release and
        // returned audio, never issue another proof to PRE or start ingress.
        let drain = matching || (!live && valid_block
            && command.admission.same_tail_format(route, observed));
        if !live || !matching {
            command.mute.hold_without_release(route);
        }
        if command.signals.quiet_release.swap(false, Ordering::AcqRel) && drain {
            command.mute.request_quiet_tail_release(route);
        }
        let receipt = command.mute.clear_native_output(
            output,
            block.frames,
            drain.then_some(observed.format.rate_hz),
            drain.then_some(route),
            None,
        );
        if receipt.status == PostMuteStatus::PassThrough {
            port.finish_block();
        }
        return (receipt, false);
    }
    if !live || !matching {
        command.mute_relay.record_post(command.binding, None);
        if !command.begun {
            port.finish_block();
            return (passive, false);
        }
        command.ingress.cancel();
        command.mute.hold_without_release(route);
        let receipt = command.mute.clear_native_output(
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
        if command.signals.start_requested.load(Ordering::Acquire) == 0 {
            if command.signals.independent_floor.load(Ordering::Acquire) {
                command.quiet.observe_post(block.input,block.channels,block.frames,observed.format.rate_hz,block.clock);
            }
            return (passive, false);
        }
        if !command
            .mute
            .begin_qualified(&command.admission, route, observed)
        {
            port.finish_block();
            return (passive, false);
        }
        command.begun = true;
    }
    let (receipt, captured) =
        command
            .ingress
            .observe_native_muted_callback(&mut command.mute, output, block);
    command
        .mute_relay
        .record_post(command.binding, receipt.ready);
    (receipt, captured)
}
