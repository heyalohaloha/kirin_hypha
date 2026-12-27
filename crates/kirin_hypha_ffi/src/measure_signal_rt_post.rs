//! Prepared SIGNAL POST callback kernel: acquire after exact admission, and
//! never treat owner revocation as proof that test audio has drained.
use super::{
    pre::{SignalExplicitPress, SignalPreStopped},
    SignalAudioPort,
};
use crate::measure_display_ffi::post_capture::{PostIngress, PostObservedBlock};
use kirin_measure::{
    measure_probe_chain_noise::ChainNoise,
    measure_probe_gate::{
        qualification::{ApprovedProbeRoute, ProbeCallbackFormat},
        ProbeMuteRelay, ProbeOutputSample, ProbeRenderClock, ProbeRunBinding, Route,
    },
    measure_probe_post_mute::{PostMute, PostMuteStatus, PostOutputReceipt},
};
use std::sync::{
    atomic::{AtomicBool, AtomicI64, AtomicU32, AtomicU64, AtomicU8, Ordering},
    Arc,
};
#[path = "measure_signal_post_auto_quiet.rs"]
mod auto_quiet;
pub(super) use auto_quiet::{DrainObservation, ShortWindow};
const STOP_INTERRUPTED: u8 = 1;
const STOP_AFTER_WAVEFORM: u8 = 2;
const STOP_WITH_PRODUCT_OUTPUT_UNPROVEN: u8 = 3;
const PRODUCT_WAVEFORM_COMPLETED: u8 = 4;
#[derive(Default)]
struct StopSignals {
    independent_floor: AtomicBool,
    product: AtomicBool,
    protected_ready: AtomicBool,
    native_clock: AtomicU64,
    native_epoch: AtomicU64,
    native_end: AtomicI64,
    candidate_clock: AtomicU64,
    candidate_epoch: AtomicU64,
    candidate_end: AtomicI64,
    start_requested: AtomicU64,
    pre_stop: AtomicU8,
    quiet_release: AtomicBool,
    measured_delay: AtomicU64,
    /// Another take of the same user action may follow this one.
    continues: AtomicBool,
    drain: auto_quiet::DrainSignals,
    noise: AtomicU32, // f32 bits of the accepted quiet peak, 0 before the first take
    sounds: AtomicBool, // the chain was louder than any noise floor before the test
}
include!("measure_signal_post_stop_control.rs");
pub struct PreparedSignalPost {
    admission: Arc<ApprovedProbeRoute>,
    binding: ProbeRunBinding,
    mute_relay: Arc<ProbeMuteRelay>,
    ingress: PostIngress,
    mute: PostMute,
    signals: Arc<StopSignals>,
    quiet: super::pre::noise::QuietInput,
    noise: ChainNoise,
    stopping: bool,
    protected_drain: Option<(u64, u64, i64, i64)>, // clock, epoch, first, end
    drain_tick: u64,
    auto_quiet: auto_quiet::Window,
    watch: auto_quiet::DrainWatch,
    formats: (ProbeCallbackFormat, ProbeCallbackFormat, bool), // admitted, drain, rebased
    begun: bool,
}
impl PreparedSignalPost {
    pub(super) fn floor_for(
        &self,
        binding: ProbeRunBinding,
    ) -> Option<&super::pre::noise::QuietInput> {
        (self.begun
            && binding == self.binding
            && self.signals.independent_floor.load(Ordering::Acquire))
        .then_some(&self.quiet)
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
        // One new latch per trial, never shared with a later generation.
        let signals = Arc::new(StopSignals::default());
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
                quiet: super::pre::noise::QuietInput::prepared(observed.format.rate_hz),
                noise: ChainNoise::default(),
                stopping: false,
                protected_drain: None,
                drain_tick: 0,
                auto_quiet: auto_quiet::Window::default(),
                watch: auto_quiet::DrainWatch::default(),
                formats: (observed, observed, false),
                begun: false,
            },
            control,
        ))
    }
}
use super::hold;
impl PreparedSignalPost {
    /// For a POST that replaces this one while it is still muted.
    fn held_marks(&self) -> u32 {
        let delay = self.signals.measured_delay.load(Ordering::Acquire);
        let rate = u64::from(self.formats.0.format.rate_hz);
        if self.mute.is_idle() {
            return 0;
        }
        let stopped = if self.signals.pre_stop.load(Ordering::Acquire) != 0 {
            hold::STOPPED
        } else {
            0
        };
        if delay.checked_sub(1).is_some_and(|lag| lag <= rate * 2) {
            return stopped;
        }
        hold::HELD | stopped
    }
}
include!("measure_signal_post_invalidation.rs");
include!("measure_signal_post_release_only.rs");
#[path = "measure_signal_post_block_report.rs"]
mod block_report;
use block_report::PostBlockReport;
/// POST takes original input only after physically clearing the same output.
/// It does not run if no command exists and rejects a wrong representation.
pub(super) fn apply_post_block<Sample: ProbeOutputSample>(
    port: &mut SignalAudioPort<PreparedSignalPost>,
    observed: ProbeCallbackFormat,
    block: PostObservedBlock<'_>,
    output_reserved_elsewhere: bool,
    transport: u8, // 1 stopped, 2 playing
    output: &mut [&mut [Sample]],
) -> PostBlockReport {
    let mut report = post_block(
        port,
        observed,
        block,
        output_reserved_elsewhere,
        transport,
        output,
    );
    if report.status != PostMuteStatus::PassThrough {
        if let Some((command, _)) = port.current_for_post_drain() {
            report.release |= command.held_marks();
        }
    }
    report
}
fn post_block<Sample: ProbeOutputSample>(
    port: &mut SignalAudioPort<PreparedSignalPost>,
    observed: ProbeCallbackFormat,
    block: PostObservedBlock<'_>,
    output_reserved_elsewhere: bool,
    transport: u8, // 1 stopped, 2 playing
    output: &mut [&mut [Sample]],
) -> PostBlockReport {
    let passive = PostOutputReceipt {
        status: PostMuteStatus::PassThrough,
        ready: None,
    };
    let Some((command, live)) = port.current_for_post_drain() else {
        return PostBlockReport::status_only(passive);
    };
    let route = command.binding.trial().route;
    if command.begun && command.mute.is_idle() {
        port.finish_block();
        return PostBlockReport::status_only(passive);
    }
    let usable_shape = !output_reserved_elsewhere
        && (1..=4096).contains(&block.frames)
        && block.binding == command.binding
        && block.route == Some(route)
        && block.sample_rate_hz == Some(observed.format.rate_hz)
        && block.frames == observed.format.callback_frames
        && block.channels == usize::from(observed.format.channels)
        && block.callback_ns.is_some_and(|ns| ns != 0)
        && output.len() == block.channels
        && output
            .iter()
            .all(|channel| channel.len() == block.frames as usize)
        && block.input.len() == block.frames as usize * block.channels;
    let valid_block = usable_shape && block.clock.is_some_and(|c| c.end(block.frames).is_some());
    let matching = valid_block && command.admission.admits_post(route, observed);
    let observed_clear = (block.route, block.sample_rate_hz, block.callback_ns);
    let pre_stop = command.signals.pre_stop.load(Ordering::Acquire);
    if pre_stop != 0 {
        command.mute_relay.record_post(command.binding, None);
        // Normal PRE completion is before the last delayed POST input.
        // Keep collecting the original input until the expected capture seals;
        // PRE must not receive a new permission to emit while waiting for it.
        let completed = matches!(pre_stop, STOP_AFTER_WAVEFORM | PRODUCT_WAVEFORM_COMPLETED);
        if completed && command.begun && live && matching && command.ingress.capture_open() {
            let (clock, frames) = (block.clock, block.frames);
            command.observe_drain(clock, frames, block.channels, block.input);
            let (receipt, captured) =
                command
                    .ingress
                    .observe_native_muted_callback(&mut command.mute, output, block);
            command.seal_proven_drain(clock, frames);
            // The old PRE proof never leaves this branch: record_post(None)
            // above is unconditional. Export only the already-completed
            // exact callback observation as a boolean for POST evidence.
            return PostBlockReport::observed(receipt, captured, observed_clear);
        }
        if !command.begun {
            port.finish_block();
            return PostBlockReport::status_only(passive);
        }
        if !command.stopping {
            let proven = completed && live && matching;
            let estimate = command.signals.measured_delay.load(Ordering::Acquire);
            if proven && estimate == u64::MAX {
                command.observe_drain(block.clock, block.frames, block.channels, block.input);
                // No new proof for PRE while waiting. Never expose any tail
                // during the non-RT correlation of the sealed capture.
                let receipt = command.mute.clear_native_output(
                    output,
                    block.frames,
                    Some(observed.format.rate_hz),
                    Some(route),
                    None,
                );
                return PostBlockReport::status_only(receipt);
            }
            let delay = if proven {
                estimate.checked_sub(1).and_then(|n| u32::try_from(n).ok())
            } else {
                None
            };
            command.stopping = true;
            command.mute.pre_stopped(route, delay);
            if delay.is_some() {
                command.credit_drain(route, block.clock);
            }
        }
        // returned audio, never issue another proof to PRE or start ingress.
        let changed_format = command.formats.2
            || observed.prepare_epoch != command.formats.0.prepare_epoch
            || !command.admission.same_tail_format(route, observed);
        let (old, new) = (command.formats.0.format, observed.format);
        let bounded = command.signals.product.load(Ordering::Acquire)
            && usable_shape
            && (8000..=384000).contains(&new.rate_hz)
            && new.wrapper == old.wrapper
            && new.precision == old.precision
            && new.channels == old.channels;
        let release_only = !live && bounded && changed_format;
        if release_only && command.formats.1 != observed {
            let mut fence = PostMute::default(); // Still muted; the old coordinate is not its origin.
            fence.accept_noise(f32::from_bits(
                command.signals.noise.load(Ordering::Acquire),
            ));
            if fence.begin_exact(route, new.rate_hz) && fence.pre_stopped(route, None) {
                command.mute = fence;
                command.formats = (command.formats.0, observed, true);
                command.protected_drain = None;
                command.signals.reset_protected_drain();
            }
        }
        let drain = matching || (!live && !changed_format && valid_block);
        let count_shape =
            bounded && (!changed_format || (release_only && command.formats.1 == observed));
        if !live || !matching {
            command.mute.hold_without_release(route);
        }
        // Product interruptions require a verified native end, consecutive
        // POST rendering, and only then the existing two-block quiet check.
        let mut release_drain = drain;
        let estimate = command.signals.measured_delay.load(Ordering::Acquire);
        let has_measured = estimate
            .checked_sub(1)
            .is_some_and(|lag| lag <= u64::from(observed.format.rate_hz) * 2);
        if changed_format
            || pre_stop == STOP_WITH_PRODUCT_OUTPUT_UNPROVEN
            || (bounded && !valid_block)
            || (pre_stop == PRODUCT_WAVEFORM_COMPLETED && !(live && matching && has_measured))
        {
            let rate = observed.format.rate_hz;
            let clock = block.clock.filter(|c| {
                count_shape && (!changed_format || c.epoch == observed.prepare_epoch.get())
            });
            let confirmed = clock
                .and_then(|clock| {
                    let end = clock.end(block.frames)?;
                    let prior = command.protected_drain.filter(|(id, epoch, _, prior_end)| {
                        (*id, *epoch, *prior_end) == (clock.clock_id, clock.epoch, clock.position)
                    });
                    // The first post-ack block is fully muted. Missing native proof,
                    // new epoch or a seek may only anchor a new conservative drain.
                    let first = prior.map_or_else(
                        || {
                            if !changed_format
                                && command
                                    .signals
                                    .confirmed_drain(clock)
                                    .is_some_and(|last| last <= clock.position)
                            {
                                clock.position
                            } else {
                                end
                            }
                        },
                        |(_, _, first, _)| first,
                    );
                    Some((clock.clock_id, clock.epoch, first, end))
                })
                .or_else(|| {
                    let tick = block
                        .callback_ns
                        .filter(|t| count_shape && *t > command.drain_tick)?;
                    command.drain_tick = tick;
                    let prior = command.protected_drain.filter(|(id, _, _, _)| *id == 0);
                    Some((
                        0,
                        0,
                        0,
                        prior.map_or(0, |(_, _, _, n)| n.saturating_add(i64::from(block.frames))),
                    ))
                });
            let old = u64::from(command.formats.0.format.rate_hz);
            let lag = estimate
                .checked_sub(1)
                .filter(|lag| *lag <= old * 2)
                .map_or_else(
                    || u64::from(rate) * 2,
                    |lag| (lag * u64::from(rate)).div_ceil(old),
                );
            let settled = confirmed.is_some_and(|(_, _, start, end)| {
                end.saturating_sub(start) >= i64::from(rate) + lag as i64
            });
            if !settled {
                command.signals.forget_release();
            }
            command
                .signals
                .protected_ready
                .store(settled, Ordering::Release);
            command.protected_drain = confirmed;
            release_drain = count_shape && settled;
        }
        // Automatic recovery is strictly narrower than the manual one: see auto_quiet.
        let unchanged = !live && !changed_format && count_shape && valid_block;
        // Without this take's own delay, time alone never returns the output.
        let bounded = has_measured;
        let proven = unchanged && transport == 1 && release_drain && bounded;
        let rate = observed.format.rate_hz;
        let quiet = command.request_proven_quiet_release(&block, rate, proven, route);
        let by_hand =
            command.mute.is_tail_active() && command.signals.quiet_release.load(Ordering::Acquire);
        command.watch_tail(block.clock, block.frames, block.channels, block.input);
        let receipt = command.signals.clear_stopped_tail(
            &mut command.mute,
            release_drain.then_some((route, observed.format.rate_hz)),
            block.frames,
            output,
        );
        let heard_quiet = command.mute.tail_input_was_quiet(route);
        command.auto_quiet.observe(quiet, heard_quiet);
        // Releasing the command lets the next take start. The speakers stay
        // muted by the endpoint for the rest of the protection time.
        let release = if command.mute.is_idle() && receipt.status != PostMuteStatus::PassThrough {
            command.release_word(pre_stop, live, by_hand, block.clock, block.frames, rate)
        } else {
            0
        };
        if receipt.status == PostMuteStatus::PassThrough {
            port.finish_block();
        }
        return PostBlockReport::released(receipt, release);
    }
    if !live || !matching {
        command.mute_relay.record_post(command.binding, None);
        if !command.begun {
            port.finish_block();
            return PostBlockReport::status_only(passive);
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
        return PostBlockReport::status_only(receipt);
    }
    if !command.begun {
        if command.signals.start_requested.load(Ordering::Acquire) == 0 {
            let peak = block.input.iter().fold(0_f32, |p, x| p.max(x.abs()));
            let rate = observed.format.rate_hz;
            command.noise.observe(peak, block.frames, rate);
            if command.signals.independent_floor.load(Ordering::Acquire) {
                command.quiet.observe_post(
                    block.input,
                    block.channels,
                    block.frames,
                    observed.format.rate_hz,
                    block.clock,
                );
            }
            return PostBlockReport::status_only(passive);
        }
        if !command
            .mute
            .begin_qualified(&command.admission, route, observed)
        {
            port.finish_block();
            return PostBlockReport::status_only(passive);
        }
        command.begun = true;
        command.fix_noise();
    }
    command.observe_drain(block.clock, block.frames, block.channels, block.input);
    let (receipt, captured) =
        command
            .ingress
            .observe_native_muted_callback(&mut command.mute, output, block);
    command
        .mute_relay
        .record_post(command.binding, receipt.ready);
    PostBlockReport::observed(receipt, captured, observed_clear)
}
#[cfg(test)]
#[path = "measure_signal_rt_post_tests.rs"]
mod tests;
