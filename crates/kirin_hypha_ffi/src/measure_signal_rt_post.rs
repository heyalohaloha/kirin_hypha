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
        ProbeMuteRelay, ProbeOutputSample, ProbeRenderClock, ProbeRunBinding, Route,
    },
    measure_probe_post_mute::{PostMute, PostMuteStatus, PostOutputReceipt},
};
use std::sync::{
    atomic::{AtomicBool, AtomicI64, AtomicU64, AtomicU8, Ordering},
    Arc,
};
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
        self.signals.product.store(true, Ordering::Release);
        self.signals.measured_delay.store(u64::MAX, Ordering::Release);
    }
    pub(super) fn finish_product_delay(&self, measured: Option<u32>) {
        let _ = self.signals.measured_delay.compare_exchange(
            u64::MAX, measured.map_or(0, |n| u64::from(n) + 1),
            Ordering::AcqRel, Ordering::Acquire,
        );
    }
    pub fn request_capture(&self, press: &SignalExplicitPress) -> bool {
        let Some(sequence) = press.sequence_for(self.binding) else {
            return false;
        };
        self.signals
            .start_requested
            .compare_exchange(0, sequence, Ordering::AcqRel, Ordering::Acquire)
            .is_ok()
    }
    pub(crate) fn note_native_pre_end(&self, clock: u64, epoch: u64, end: i64) {
        // The sole control owner receives receipts in order. A later missing
        // or suppressed Rust write cannot match an older native end.
        self.signals.native_clock.store(clock, Ordering::Relaxed);
        self.signals.native_epoch.store(epoch, Ordering::Relaxed);
        self.signals.native_end.store(end, Ordering::Release);
    }
    pub fn note_pre_stopped(&self, stopped: SignalPreStopped) -> Result<(), SignalPreStopped> {
        let Some((completed, attempted, candidate_end)) = stopped.output_evidence(self.binding) else {
            return Err(stopped);
        };
        let protected = attempted && self.signals.product.load(Ordering::Acquire);
        let state = match (completed, protected) {
            (true, true) => PRODUCT_WAVEFORM_COMPLETED,
            (true, false) => STOP_AFTER_WAVEFORM,
            (false, true) => STOP_WITH_PRODUCT_OUTPUT_UNPROVEN,
            (false, false) => STOP_INTERRUPTED,
        };
        if let Some(end) = candidate_end.filter(|e| e.position > 0) {
            self.signals.candidate_clock.store(end.clock_id, Ordering::Relaxed);
            self.signals.candidate_epoch.store(end.epoch, Ordering::Relaxed);
            self.signals.candidate_end.store(end.position, Ordering::Release);
        }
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
        self.signals.request_release()
    }
    pub(super) fn forget_release(&self) {
        self.signals.forget_release();
    }
}
impl StopSignals {
    fn request_release(&self) -> bool {
        (matches!(self.pre_stop.load(Ordering::Acquire), STOP_INTERRUPTED | STOP_AFTER_WAVEFORM)
            || self.protected_ready.load(Ordering::Acquire))
            && !self.quiet_release.swap(true, Ordering::AcqRel)
    }
    fn forget_release(&self) {
        self.quiet_release.store(false, Ordering::Release);
    }
    fn confirmed_drain(&self, clock: ProbeRenderClock) -> Option<i64> {
        let end = self.candidate_end.load(Ordering::Acquire);
        (end > 0 && end == self.native_end.load(Ordering::Acquire)
            && clock.clock_id == self.candidate_clock.load(Ordering::Relaxed)
            && clock.epoch == self.candidate_epoch.load(Ordering::Relaxed)
            && clock.clock_id == self.native_clock.load(Ordering::Relaxed)
            && clock.epoch == self.native_epoch.load(Ordering::Relaxed)).then_some(end)
    }
    fn clear_stopped_tail<Sample: ProbeOutputSample>(
        &self,
        mute: &mut PostMute,
        drain: Option<(Route, u32)>,
        frames: u32,
        output: &mut [&mut [Sample]],
    ) -> PostOutputReceipt {
        // The press belongs to this trial. The permission to release is
        // still earned anew on each eligible, independently quiet block.
        if let Some((route, _)) = drain {
            if self.quiet_release.load(Ordering::Acquire) {
                mute.request_quiet_tail_release(route);
            }
        }
        let receipt = mute.clear_native_output(
            output,
            frames,
            drain.map(|(_, rate)| rate),
            drain.map(|(route, _)| route),
            None,
        );
        // The last quiet proof itself is still muted; only the following
        // callback can report that pass-through was actually restored.
        if receipt.status == PostMuteStatus::PassThrough {
            self.forget_release();
        }
        receipt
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
    protected_drain: Option<(u64, u64, i64, i64)>, // clock, epoch, first, end
    drain_tick: u64,
    formats: (ProbeCallbackFormat, ProbeCallbackFormat, bool), // admitted, drain, rebased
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
                quiet: super::pre::noise::QuietInput::default(),
                stopping: false, protected_drain: None,
                drain_tick: 0, formats: (observed, observed, false),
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
pub(super) fn post_release_render_allowed(port: &mut SignalAudioPort<PreparedSignalPost>) -> bool {
    port.current_for_post_drain().is_some_and(|(command, live)| !live && command.begun
        && command.signals.product.load(Ordering::Acquire) && command.signals.pre_stop.load(Ordering::Acquire) != 0)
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
    let usable_shape = !output_reserved_elsewhere && (1..=4096).contains(&block.frames)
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
    let pre_stop = command.signals.pre_stop.load(Ordering::Acquire);
    if pre_stop != 0 {
        command.mute_relay.record_post(command.binding, None);
        // Normal PRE completion is before the last delayed POST input.
        // Keep collecting the original input until the expected capture seals;
        // PRE must not receive a new permission to emit while waiting for it.
        let completed = matches!(pre_stop, STOP_AFTER_WAVEFORM | PRODUCT_WAVEFORM_COMPLETED);
        if completed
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
            let proven = completed && live && matching;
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
        // returned audio, never issue another proof to PRE or start ingress.
        let changed_format = command.formats.2 || observed.prepare_epoch != command.formats.0.prepare_epoch
            || !command.admission.same_tail_format(route, observed);
        let (old, new) = (command.formats.0.format, observed.format);
        let bounded = command.signals.product.load(Ordering::Acquire) && usable_shape
            && (8000..=384000).contains(&new.rate_hz) && new.wrapper == old.wrapper
            && new.precision == old.precision && new.channels == old.channels;
        let release_only = !live && bounded && changed_format;
        if release_only && command.formats.1 != observed {
            let mut fence = PostMute::default(); // Still muted; the old coordinate is not its origin.
            if fence.begin_exact(route, new.rate_hz) && fence.pre_stopped(route, None) {
                command.mute = fence;
                command.formats = (command.formats.0, observed, true);
                command.protected_drain = None;
                command.signals.protected_ready.store(false, Ordering::Release);
                command.signals.forget_release();
            }
        }
        let drain = matching || (!live && !changed_format && valid_block);
        let count_shape = bounded && (!changed_format || (release_only && command.formats.1 == observed));
        if !live || !matching {
            command.mute.hold_without_release(route);
        }
        // Product interruptions require a verified native end, consecutive
        // POST rendering, and only then the existing two-block quiet check.
        let mut release_drain = drain;
        let estimate = command.signals.measured_delay.load(Ordering::Acquire);
        let has_measured = estimate.checked_sub(1)
            .is_some_and(|lag| lag <= u64::from(observed.format.rate_hz) * 2);
        if changed_format || pre_stop == STOP_WITH_PRODUCT_OUTPUT_UNPROVEN
            || (bounded && !valid_block)
            || (pre_stop == PRODUCT_WAVEFORM_COMPLETED && !(live && matching && has_measured))
        {
            let rate = observed.format.rate_hz;
            let clock = block.clock.filter(|c| count_shape && (!changed_format || c.epoch == observed.prepare_epoch.get()));
            let confirmed = clock.and_then(|clock| {
                let end = clock.end(block.frames)?;
                let prior = command.protected_drain.filter(|(id, epoch, _, prior_end)|
                    (*id, *epoch, *prior_end) == (clock.clock_id, clock.epoch, clock.position));
                // The first post-ack block is fully muted. Missing native proof,
                // new epoch or a seek may only anchor a new conservative drain.
                let first = prior.map_or_else(|| {
                    if !changed_format && command.signals.confirmed_drain(clock).is_some_and(|last| last <= clock.position) {
                        clock.position
                    } else { end }
                }, |(_, _, first, _)| first);
                Some((clock.clock_id, clock.epoch, first, end))
            }).or_else(|| {
                let tick = block.callback_ns.filter(|t| count_shape && *t > command.drain_tick)?;
                command.drain_tick = tick;
                let prior = command.protected_drain.filter(|(id, _, _, _)| *id == 0);
                Some((0, 0, 0, prior.map_or(0, |(_, _, _, n)| n.saturating_add(i64::from(block.frames)))))
            });
            let old = u64::from(command.formats.0.format.rate_hz);
            let lag = estimate.checked_sub(1).filter(|lag| *lag <= old * 2)
                .map_or(u64::from(rate) * 2, |lag| (lag * u64::from(rate) + old - 1) / old);
            let settled = confirmed.is_some_and(|(_, _, start, end)| end.saturating_sub(start) >= i64::from(rate) + lag as i64);
            if ! settled { command.signals.forget_release(); }
            command.signals.protected_ready.store(settled, Ordering::Release);
            command.protected_drain = confirmed;
            release_drain = count_shape && settled;
        }
        let receipt = command.signals.clear_stopped_tail(
            &mut command.mute,
            release_drain.then_some((route, observed.format.rate_hz)),
            block.frames,
            output,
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
#[cfg(test)]
mod tests {
    use super::*;

    const ROUTE: Route = Route {
        plan: 7,
        prepare_epoch: 5,
        exact_pair: 9,
    };
    const VALID: Option<(Route, u32)> = Some((ROUTE, 48_000));

    fn tail() -> (PostMute, StopSignals) {
        let mut mute = PostMute::default();
        assert!(mute.begin_exact(ROUTE, 48_000));
        assert!(mute.pre_stopped(ROUTE, None));
        let signals = StopSignals::default();
        assert!(!signals.request_release());
        signals.pre_stop.store(STOP_INTERRUPTED, Ordering::Release);
        (mute, signals)
    }

    fn observe(
        mute: &mut PostMute,
        signals: &StopSignals,
        drain: Option<(Route, u32)>,
        value: f32,
    ) -> PostMuteStatus {
        let mut block = [value; 32];
        let receipt = signals.clear_stopped_tail(mute, drain, 32, &mut [&mut block]);
        assert_eq!(receipt.ready, None);
        if receipt.status == PostMuteStatus::PassThrough {
            assert_eq!(block, [value; 32]);
        } else {
            assert_eq!(block, [0.0; 32]);
        }
        receipt.status
    }

    #[test]
    fn quiet_press_across_an_ineligible_block_requires_two_fresh_quiet_blocks() {
        use PostMuteStatus::{PassThrough, TailActive};
        for audio_returns in [false, true] {
            let (mut mute, signals) = tail();
            assert_eq!(observe(&mut mute, &signals, VALID, 0.0), TailActive);
            assert!(signals.request_release());
            assert_eq!(observe(&mut mute, &signals, None, 0.1), TailActive);
            assert!(signals.quiet_release.load(Ordering::Acquire));
            // Reversing swap and drain alone loses the press right here:
            // the previous invalid block reset PostMute's quiet evidence.
            assert_eq!(observe(&mut mute, &signals, VALID, 0.0), TailActive);
            assert!(signals.quiet_release.load(Ordering::Acquire));
            if audio_returns {
                assert_eq!(observe(&mut mute, &signals, VALID, 0.1), TailActive);
                assert_eq!(observe(&mut mute, &signals, VALID, 0.0), TailActive);
            }
            assert_eq!(observe(&mut mute, &signals, VALID, 0.0), TailActive);
            assert_eq!(observe(&mut mute, &signals, VALID, 0.2), PassThrough);
            assert!(!signals.quiet_release.load(Ordering::Acquire));
        }
    }

    #[test]
    fn quiet_press_is_not_a_release_for_a_stopped_or_replaced_generation() {
        let (mut mute, old) = tail();
        assert!(old.request_release());
        old.forget_release();
        let (mut next_mute, next) = tail();
        for _ in 0..4 {
            for (m, s) in [(&mut mute, &old), (&mut next_mute, &next)] {
                assert_eq!(observe(m, s, VALID, 0.0), PostMuteStatus::TailActive);
            }
        }
        assert!(old.request_release());
        for _ in 0..4 {
            assert_eq!(observe(&mut next_mute, &next, VALID, 0.0), PostMuteStatus::TailActive);
        }
        assert!(next.request_release());
        assert_eq!(observe(&mut next_mute, &next, VALID, 0.0), PostMuteStatus::TailActive);
        assert_eq!(observe(&mut next_mute, &next, VALID, 0.2), PostMuteStatus::PassThrough);
    }
}
