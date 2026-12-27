//! What the muted POST input did around the end of one take. The same samples
//! already feed the capture and the tail check; nothing here releases output.
//!
//! The first take of a recipe keeps the whole 2 s delay search. A repeat of the
//! identical waveform may end its capture early only when its onset is at the
//! same sample, its tail ends no later, and the input has then stayed quiet for
//! both 1.1 s plus the delay and the first take's tail plus 0.25 s.
use super::super::super::hold;
use super::super::{
    PreparedSignalPost, SignalPostStopControl, StopSignals, PRODUCT_WAVEFORM_COMPLETED,
    STOP_WITH_PRODUCT_OUTPUT_UNPROVEN,
};
use kirin_measure::{
    measure_probe_chain_noise::QUIET_PEAK,
    measure_probe_gate::{ProbeOutputSample, ProbeRenderClock, Route},
    measure_probe_post_mute::{PostMute, PostMuteStatus, PostOutputReceipt},
};
use std::sync::atomic::{AtomicBool, AtomicI64, Ordering};

/// Taken from a full-window first take; all positions are relative to its PRE write.
#[derive(Clone, Copy, Debug)]
pub(in super::super::super) struct ShortWindow {
    pub table_frames: i64,
    pub onset: i64,
    pub tail: i64,
    pub delay: u32,
}

/// One finished capture, as the control thread may read it.
#[derive(Clone, Copy, Debug)]
pub(in super::super::super) struct DrainObservation {
    /// First non-quiet sample, from the start of the PRE write.
    pub onset: i64,
    /// Frames after the PRE write end until the input was last non-quiet.
    pub tail: i64,
    pub sealed_early: bool,
}

#[derive(Default)]
pub(in super::super) struct DrainSignals {
    expect: AtomicBool,
    table_frames: AtomicI64,
    onset: AtomicI64,
    tail: AtomicI64,
    delay: AtomicI64,
    seen: AtomicBool,
    first: AtomicI64,
    last: AtomicI64,
    end: AtomicI64,
    early: AtomicBool,
}

#[derive(Default)]
pub(in super::super) struct DrainWatch {
    next: Option<(u64, u64, i64)>,
    since: i64,
    first: Option<i64>,
    last: Option<i64>,
    noise: f32,
}

impl DrainWatch {
    fn observe<S: Copy + Into<f64>>(
        &mut self,
        clock: Option<ProbeRenderClock>,
        frames: u32,
        channels: usize,
        input: &[S],
    ) {
        let span = clock.and_then(|c| Some((c, c.end(frames)?)));
        let Some((clock, end)) = span.filter(|_| input.len() == frames as usize * channels) else {
            self.next = None;
            return;
        };
        if self.next != Some((clock.clock_id, clock.epoch, clock.position)) {
            self.since = clock.position;
        }
        self.next = Some((clock.clock_id, clock.epoch, end));
        let limit = f64::from(self.noise.max(QUIET_PEAK));
        for (frame, samples) in input.chunks_exact(channels.max(1)).enumerate() {
            let loud = samples.iter().any(|&s| {
                let v: f64 = s.into();
                !v.is_finite() || v.abs() >= limit
            });
            if loud {
                let at = clock.position + frame as i64;
                self.first.get_or_insert(at);
                self.last = Some(at);
            }
        }
    }

    /// Continuous quiet after `pre_end`, up to an exclusive position that the
    /// observation reaches without a gap.
    fn quiet_until(&self, clock: ProbeRenderClock, position: i64, pre_end: i64) -> u64 {
        if self.next != Some((clock.clock_id, clock.epoch, position)) {
            return 0;
        }
        let from = self
            .last
            .map_or(self.since, |last| self.since.max(last + 1))
            .max(pre_end);
        u64::try_from(position - from).unwrap_or(0)
    }
}

impl StopSignals {
    pub(in super::super) fn clear_stopped_tail<Sample: ProbeOutputSample>(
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

impl PreparedSignalPost {
    /// From here on the input may hold a test sound. A take of a running action
    /// keeps the noise of its first one, so a decaying tail never raises it.
    pub(in super::super) fn fix_noise(&mut self) {
        let known = f32::from_bits(self.signals.noise.load(Ordering::Acquire));
        let quiet = if known > 0.0 {
            known
        } else {
            self.noise.quiet_peak().unwrap_or(QUIET_PEAK)
        };
        self.signals.noise.store(quiet.to_bits(), Ordering::Release);
        self.signals
            .sounds
            .store(self.noise.sounds(), Ordering::Release);
        self.mute.accept_noise(quiet);
        self.watch.noise = quiet;
    }

    pub(in super::super) fn observe_drain<S: Copy + Into<f64>>(
        &mut self,
        clock: Option<ProbeRenderClock>,
        frames: u32,
        channels: usize,
        input: &[S],
    ) {
        self.watch.observe(clock, frames, channels, input);
        let s = &self.signals.drain;
        if let (Some(first), Some(last)) = (self.watch.first, self.watch.last) {
            s.first.store(first, Ordering::Relaxed);
            s.last.store(last, Ordering::Relaxed);
            s.seen.store(true, Ordering::Release);
        }
        if let Some(end) = clock.and_then(|c| self.signals.confirmed_drain(c)) {
            s.end.store(end, Ordering::Release);
        }
    }

    /// `current` has not been observed yet; only the earlier blocks count.
    pub(in super::super) fn credit_drain(
        &mut self,
        route: Route,
        current: Option<ProbeRenderClock>,
    ) {
        if let Some((clock, end)) =
            current.and_then(|c| Some((c, self.signals.confirmed_drain(c)?)))
        {
            let quiet = self.watch.quiet_until(clock, clock.position, end);
            self.mute.credit_quiet(route, quiet);
        }
    }

    /// The POST input while its output is being released; no observation of the take.
    pub(in super::super) fn watch_tail<S: Copy + Into<f64>>(
        &mut self,
        clock: Option<ProbeRenderClock>,
        frames: u32,
        channels: usize,
        input: &[S],
    ) {
        self.watch.observe(clock, frames, channels, input);
    }

    /// What the endpoint still has to keep muted after this command released.
    /// The protection is the one from before repeats could end early: 2 s of
    /// delay search, the measured delay and 1 s, all counted from the PRE end,
    /// ending in 1 s of quiet. A release by the user's hand asks for nothing.
    pub(in super::super) fn release_word(
        &self,
        pre_stop: u8,
        live: bool,
        by_hand: bool,
        clock: Option<ProbeRenderClock>,
        frames: u32,
        rate: u32,
    ) -> u32 {
        if by_hand
            || !matches!(
                pre_stop,
                PRODUCT_WAVEFORM_COMPLETED | STOP_WITH_PRODUCT_OUTPUT_UNPROVEN
            )
        {
            return hold::DONE;
        }
        let second = i64::from(rate);
        let delay = self
            .signals
            .measured_delay
            .load(Ordering::Acquire)
            .checked_sub(1)
            .and_then(|lag| i64::try_from(lag).ok())
            .filter(|lag| *lag <= second * 2)
            .unwrap_or(0);
        let mut left = second * 3 + delay;
        let mut quiet = 0;
        if let Some((clock, end, last)) =
            clock.and_then(|c| Some((c, c.end(frames)?, self.signals.confirmed_drain(c)?)))
        {
            left = (last + left - end).max(0);
            quiet = i64::try_from(self.watch.quiet_until(clock, end, last)).unwrap_or(0);
        }
        let need = left.max(second - quiet.min(second));
        // A withdrawn or interrupted take has no successor to wait for.
        let follows = live
            && pre_stop == PRODUCT_WAVEFORM_COMPLETED
            && self.signals.continues.load(Ordering::Acquire);
        hold::release_word(need, follows)
    }

    pub(in super::super) fn seal_proven_drain(
        &mut self,
        clock: Option<ProbeRenderClock>,
        frames: u32,
    ) {
        let s = &self.signals.drain;
        if !s.expect.load(Ordering::Acquire)
            || self.signals.pre_stop.load(Ordering::Acquire) != PRODUCT_WAVEFORM_COMPLETED
            || !self.ingress.capture_open()
        {
            return;
        }
        let rate = i64::from(self.formats.0.format.rate_hz);
        let Some((clock, position, end)) =
            clock.and_then(|c| Some((c, c.end(frames)?, self.signals.confirmed_drain(c)?)))
        else {
            return;
        };
        let start = end - s.table_frames.load(Ordering::Relaxed);
        let tail = s.tail.load(Ordering::Relaxed);
        // 1.1 s, not 1 s: a static step reads the capture's last 100 ms as its
        // quiet reference, at least 1 s after the delayed body.
        let need = (rate + rate / 10 + s.delay.load(Ordering::Relaxed)).max(tail + rate / 4);
        let onset = s.onset.load(Ordering::Relaxed);
        // Noise moves where the identical fade-in crosses the limit, by less than 1 ms.
        let shift = if self.watch.noise > QUIET_PEAK {
            rate / 1000
        } else {
            0
        };
        // 10 ms of allowance for where the identical tail crosses the limit.
        if self
            .watch
            .first
            .is_none_or(|first| (first - start - onset).abs() > shift)
            || self
                .watch
                .last
                .is_none_or(|last| last + 1 - end > tail + rate / 100)
            || self.watch.quiet_until(clock, position, end) < need as u64
        {
            return;
        }
        s.early.store(true, Ordering::Release);
        if !self.ingress.seal_early() {
            s.early.store(false, Ordering::Release);
        }
    }
}

impl SignalPostStopControl {
    /// Before publication only; 0 while no take of this action has begun.
    pub(in super::super::super) fn expect_noise(&self, quiet_peak: f32) {
        self.signals
            .noise
            .store(quiet_peak.to_bits(), Ordering::Release);
    }

    pub(in super::super::super) fn noise(&self) -> f32 {
        f32::from_bits(self.signals.noise.load(Ordering::Acquire))
    }

    /// Before publication only.
    pub(in super::super::super) fn expect_short_window(&self, window: ShortWindow) {
        let s = &self.signals.drain;
        s.table_frames.store(window.table_frames, Ordering::Relaxed);
        s.onset.store(window.onset, Ordering::Relaxed);
        s.tail.store(window.tail, Ordering::Relaxed);
        s.delay.store(i64::from(window.delay), Ordering::Relaxed);
        s.expect.store(true, Ordering::Release);
    }

    /// Meaningful after the capture is sealed.
    pub(in super::super::super) fn drain_observation(
        &self,
        table_frames: i64,
    ) -> Option<DrainObservation> {
        let s = &self.signals.drain;
        let end = s.end.load(Ordering::Acquire);
        if end <= 0 || !s.seen.load(Ordering::Acquire) {
            return None;
        }
        Some(DrainObservation {
            onset: s.first.load(Ordering::Relaxed) - (end - table_frames),
            tail: (s.last.load(Ordering::Relaxed) + 1 - end).max(0),
            sealed_early: s.early.load(Ordering::Acquire),
        })
    }
}
