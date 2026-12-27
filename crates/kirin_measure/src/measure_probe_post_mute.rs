//! MEASURE U02: POST output fencing. No host-facing binding or audio capture.
use crate::measure_probe_chain_noise::QUIET_PEAK;
use crate::measure_probe_gate::{PostMuteProof, ProbeOutputSample, ProbeRenderClock, Route};

const TAIL_LIMIT_SECONDS: u32 = 30;

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
enum State {
    #[default]
    Idle,
    Muting(Route),
    Tail {
        route: Route,
        minimum_frames: u32,
        elapsed_frames: u32,
    },
    TailActive(Route),
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum PostMuteStatus {
    PassThrough,
    Muted,
    TailActive,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct PostOutputReceipt {
    pub status: PostMuteStatus,
    /// The PRE may use this only for the exact same, currently armed route.
    /// A receipt is issued after this block's output has actually been cleared.
    pub ready: Option<PostMuteProof>,
}

impl PostOutputReceipt {
    /// Confirms this exact POST callback, not only an armed or tail state.
    /// This does not establish stimulus arrival or an independent leak witness.
    pub fn confirms_cleared_callback(self, route: Route, rate: u32, callback_ns: u64) -> bool {
        self.status == PostMuteStatus::Muted
            && self
                .ready
                .is_some_and(|proof| proof.confirms(route, rate, callback_ns))
    }
}

/// One completed clear of the exact POST callback shape. No caller can
/// attach a prior mute receipt to a different frame/channel count.
pub struct PostCaptureClear {
    receipt: PostOutputReceipt,
    frames: u32,
    channels: usize,
    clock: ProbeRenderClock,
}

impl PostCaptureClear {
    pub fn confirmed_clock(
        &self,
        route: Route,
        rate: u32,
        callback_ns: u64,
        frames: u32,
        channels: usize,
    ) -> Option<ProbeRenderClock> {
        (self.frames == frames
            && self.channels == channels
            && self
                .receipt
                .confirms_cleared_callback(route, rate, callback_ns))
        .then_some(self.clock)
    }
}

#[derive(Clone, Copy, Debug, Default)]
pub struct PostMute {
    state: State,
    rate: u32,
    quiet_seen: bool,
    release_requested: bool,
    noise: f32,
}

impl PostMute {
    /// The input is quiet strictly below this peak: -100 dBFS, or what the
    /// chain's own noise measured before the first test sound allows.
    pub fn accept_noise(&mut self, quiet_peak: f32) {
        self.noise = quiet_peak;
    }

    /// Production entry: POST cannot acquire mute from an unqualified
    /// route, even when the raw route itself is well formed.
    pub fn begin_qualified(
        &mut self,
        admission: &crate::measure_probe_gate::qualification::ApprovedProbeRoute,
        route: Route,
        observed: crate::measure_probe_gate::qualification::ProbeCallbackFormat,
    ) -> bool {
        admission.admits_post(route, observed) && self.begin_exact(route, observed.format.rate_hz)
    }

    pub fn begin_exact(&mut self, route: Route, rate: u32) -> bool {
        if self.state != State::Idle
            || route.plan == 0
            || route.prepare_epoch == 0
            || route.exact_pair == 0
            || !(8_000..=384_000).contains(&rate)
        {
            return false;
        }
        self.rate = rate;
        self.quiet_seen = false;
        self.release_requested = false;
        self.state = State::Muting(route);
        true
    }

    /// Called only after PRE has stopped. Missing/excess latency means hold
    /// output in the fail-closed tail until a new block proves it is quiet and
    /// the user explicitly releases it; do not reuse an earlier quiet proof.
    pub fn pre_stopped(&mut self, route: Route, proven_delay_frames: Option<u32>) -> bool {
        if self.state != State::Muting(route) {
            return false;
        }
        self.quiet_seen = false;
        self.state = match proven_delay_frames.filter(|&delay| delay <= self.rate * 2) {
            Some(delay) => State::Tail {
                route,
                minimum_frames: self.rate + delay,
                elapsed_frames: 0,
            },
            None => State::TailActive(route),
        };
        true
    }

    /// An uncertain or revoked route must not grant permission to unmute.
    /// This transition makes no claim that PRE has actually stopped.
    pub fn hold_without_release(&mut self, route: Route) {
        if matches!(self.state, State::Muting(current) | State::Tail { route: current, .. } if current == route)
        {
            self.state = State::TailActive(route);
            self.quiet_seen = false;
            self.release_requested = false;
        }
    }

    /// Explicit release is only a request. It is consumed by the next
    /// still-muted block, and that block must independently prove silence.
    pub fn request_quiet_tail_release(&mut self, route: Route) -> bool {
        if self.state != State::TailActive(route) || !self.quiet_seen || self.release_requested {
            return false;
        }
        self.release_requested = true;
        true
    }

    /// Quiet observed without a gap after the verified PRE end, while the delay
    /// was still being estimated, counts toward the same minimum tail. It never
    /// releases by itself: the next muted block must also be quiet.
    pub fn credit_quiet(&mut self, route: Route, quiet_frames: u64) -> bool {
        let State::Tail {
            route: current,
            minimum_frames,
            ..
        } = self.state
        else {
            return false;
        };
        if current != route || quiet_frames < u64::from(minimum_frames) {
            return false;
        }
        self.state = State::Tail {
            route,
            minimum_frames,
            elapsed_frames: minimum_frames,
        };
        true
    }

    /// The user let the output go (a press, or the DAW playing again). Only
    /// for a caller that knows PRE has stopped.
    pub fn release_now(&mut self, route: Route) {
        if matches!(self.state, State::Muting(current) | State::Tail { route: current, .. }
            | State::TailActive(current) if current == route)
        {
            self.state = State::Idle;
        }
    }

    /// The command no longer clears anything after the current block.
    pub fn is_idle(&self) -> bool {
        self.state == State::Idle
    }

    /// Only a user's or an automatic quiet release can end this state.
    pub fn is_tail_active(&self) -> bool {
        matches!(self.state, State::TailActive(_))
    }

    /// Reporting only: reuses the exact per-channel sample check already run
    /// before clearing the POST output. It cannot authorize a release.
    pub fn tail_input_was_quiet(&self, route: Route) -> bool {
        self.state == State::TailActive(route) && self.quiet_seen
    }

    /// Same U02 processing, with the actual cleared buffer shape bound to
    /// its receipt. This certifies neither stimulus arrival nor leak safety.
    pub fn clear_output_for_capture(
        &mut self,
        out: &mut [&mut [f32]],
        frames: u32,
        observed_rate: Option<u32>,
        observed_route: Option<Route>,
        callback_ns: Option<u64>,
        observed_clock: Option<ProbeRenderClock>,
    ) -> (PostOutputReceipt, Option<PostCaptureClear>) {
        self.clear_native_output_for_capture(
            out,
            frames,
            observed_rate,
            observed_route,
            callback_ns,
            observed_clock,
        )
    }

    pub fn clear_native_output_for_capture<Sample: ProbeOutputSample>(
        &mut self,
        out: &mut [&mut [Sample]],
        frames: u32,
        observed_rate: Option<u32>,
        observed_route: Option<Route>,
        callback_ns: Option<u64>,
        observed_clock: Option<ProbeRenderClock>,
    ) -> (PostOutputReceipt, Option<PostCaptureClear>) {
        let channels = out.len();
        let receipt =
            self.clear_native_output(out, frames, observed_rate, observed_route, callback_ns);
        let evidence = observed_clock
            .filter(|clock| {
                clock.end(frames).is_some()
                    && receipt.status == PostMuteStatus::Muted
                    && receipt.ready.is_some()
            })
            .map(|clock| PostCaptureClear {
                receipt,
                frames,
                channels,
                clock,
            });
        (receipt, evidence)
    }

    /// Invoke after POST has consumed the input. Idle never reads or modifies
    /// samples. While active, every supplied output is zeroed even if its
    /// layout is invalid; an invalid block can provide no proof to PRE.
    pub fn clear_output(
        &mut self,
        out: &mut [&mut [f32]],
        frames: u32,
        observed_rate: Option<u32>,
        observed_route: Option<Route>,
        callback_ns: Option<u64>,
    ) -> PostOutputReceipt {
        self.clear_native_output(out, frames, observed_rate, observed_route, callback_ns)
    }

    pub fn clear_native_output<Sample: ProbeOutputSample>(
        &mut self,
        out: &mut [&mut [Sample]],
        frames: u32,
        observed_rate: Option<u32>,
        observed_route: Option<Route>,
        callback_ns: Option<u64>,
    ) -> PostOutputReceipt {
        if self.state == State::Idle {
            return PostOutputReceipt {
                status: PostMuteStatus::PassThrough,
                ready: None,
            };
        }

        let complete = (1..=4096).contains(&frames)
            && (1..=2).contains(&out.len())
            && out.iter().all(|ch| ch.len() == frames as usize);
        let route = match self.state {
            State::Idle => unreachable!("returned before touching inactive output"),
            State::Muting(route) | State::Tail { route, .. } | State::TailActive(route) => route,
        };
        let same_context = observed_rate == Some(self.rate) && observed_route == Some(route);
        let mut quiet = complete && same_context;
        let limit = self.noise.max(QUIET_PEAK);
        for channel in out {
            for sample in channel.iter_mut() {
                quiet &= sample.below_quiet(limit);
                *sample = Sample::from_probe(0.0);
            }
        }
        self.quiet_seen = quiet;
        if !same_context {
            // Missing or changed live route/format cannot certify an old route
            // or clear its pending tail release.
            self.state = State::TailActive(route);
            self.release_requested = false;
            return PostOutputReceipt {
                status: PostMuteStatus::TailActive,
                ready: None,
            };
        }
        match self.state {
            State::Idle => unreachable!("returned before touching inactive output"),
            State::Muting(route) => PostOutputReceipt {
                status: PostMuteStatus::Muted,
                ready: callback_ns
                    .filter(|&time| complete && time > 0)
                    .map(|time| PostMuteProof::from_cleared_output(route, time, self.rate)),
            },
            State::Tail {
                route,
                minimum_frames,
                elapsed_frames,
            } => {
                let elapsed = elapsed_frames.saturating_add(if complete { frames } else { 0 });
                let limit = self.rate * TAIL_LIMIT_SECONDS;
                self.state = if elapsed > limit || (elapsed == limit && !quiet) {
                    State::TailActive(route)
                } else if elapsed >= minimum_frames && quiet {
                    State::Idle // This entire block was still muted.
                } else {
                    State::Tail {
                        route,
                        minimum_frames,
                        elapsed_frames: elapsed,
                    }
                };
                PostOutputReceipt {
                    status: if self.state == State::TailActive(route) {
                        PostMuteStatus::TailActive
                    } else {
                        PostMuteStatus::Muted
                    },
                    ready: None,
                }
            }
            State::TailActive(_) => {
                // Do not unmute because an earlier block was quiet. A failed
                // request is consumed, not carried into later silence.
                if std::mem::take(&mut self.release_requested) && quiet {
                    self.state = State::Idle;
                }
                PostOutputReceipt {
                    status: PostMuteStatus::TailActive,
                    ready: None,
                }
            }
        }
    }
}

#[cfg(test)]
mod tests;
