//! MEASURE U01: a no-I/O, no-allocation gate. It never writes any audio.
#[path = "measure_probe_capture_proof.rs"]
mod capture_proof;
pub use capture_proof::{
    AcceptedProbeRepeat, ProbeRepeatMark, ProbeRepeatSeries, ProbeRunBinding, ProbeSpanExpectation,
};

#[path = "measure_probe_qualification.rs"]
pub mod qualification;

#[path = "measure_probe_mute_relay.rs"]
mod mute_relay;
pub use mute_relay::ProbeMuteRelay;

/// Supported native output types; a probe never fabricates a double from
/// another callback. Conversion is only of its own generated f32 waveform.
pub trait ProbeOutputSample: Copy {
    fn from_probe(sample: f32) -> Self;
    fn below_quiet(self, limit: f32) -> bool;
}

impl ProbeOutputSample for f32 {
    fn from_probe(sample: f32) -> Self {
        sample
    }
    fn below_quiet(self, limit: f32) -> bool {
        self.is_finite() && self.abs() < limit
    }
}

impl ProbeOutputSample for f64 {
    fn from_probe(sample: f32) -> Self {
        f64::from(sample)
    }
    fn below_quiet(self, limit: f32) -> bool {
        self.is_finite() && self.abs() < f64::from(limit)
    }
}

pub const SILENCE_PEAK: f32 = 1.0e-6; // strictly below -120 dBFS

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Wrapper {
    Au,
    Vst3,
    Aax,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct HostFormat {
    pub host_id: u32,
    pub host_version: u32,
    pub wrapper: Wrapper,
}

// Empty until the supervisor validates both independent physical safety rows.
const PROVEN_FORMATS: &[HostFormat] = &[];

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct Route {
    pub plan: u64,
    pub prepare_epoch: u64,
    pub exact_pair: u64,
}

impl Route {
    fn valid(self) -> bool {
        self.plan != 0 && self.prepare_epoch != 0 && self.exact_pair != 0
    }
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Transport {
    Playing,
    Stopped,
    Unknown,
}

/// Proof from a completed POST mute block in the same monotonic clock domain.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct PostMuteProof {
    route: Route,
    callback_ns: u64,
    sample_rate: u32,
}

impl PostMuteProof {
    pub(crate) fn from_cleared_output(route: Route, callback_ns: u64, sample_rate: u32) -> Self {
        Self {
            route,
            callback_ns,
            sample_rate,
        }
    }

    pub(crate) fn confirms(self, route: Route, rate: u32, callback_ns: u64) -> bool {
        self.route == route && self.sample_rate == rate && self.callback_ns == callback_ns
    }
}

/// Verified native render span or a stopped pair-local span, never the DAW playhead.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct ProbeRenderClock {
    pub source: crate::CaptureClockSource,
    /// One shared authority for both sides, never a separate counter per instance.
    pub clock_id: u64,
    pub epoch: u64,
    pub position: i64,
}

impl ProbeRenderClock {
    /// Reject a missing authority or overflow before using this render span.
    pub fn end(self, frames: u32) -> Option<i64> {
        if !(self.source == crate::CaptureClockSource::AudioRenderTimeline
            || (self.source == crate::CaptureClockSource::StoppedPair && self.position >= 0))
            || self.clock_id == 0
            || self.epoch == 0
            || frames == 0
        {
            return None;
        }
        self.position.checked_add(i64::from(frames))
    }
}

#[derive(Clone, Copy, Debug)]
pub struct BlockEvidence {
    pub host: HostFormat,
    pub sample_rate: u32,
    pub frames: u32,
    pub transport: Transport,
    pub recording: Option<bool>,
    pub offline: Option<bool>,
    pub bypass: Option<bool>,
    pub position: Option<i64>,
    pub callback_ns: Option<u64>,
    pub input_peak: Option<f32>,
    pub route: Option<Route>,
    pub post_muted: Option<PostMuteProof>,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Withhold {
    NotRequested,
    StateUnknown,
    DawPlaying,
    Recording,
    Rendering,
    Bypassed,
    InputActive,
    NoPair,
    RouteChanged,
    UserStopped,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum Decision {
    PassThrough(Withhold),
    MayEmit,
}

#[derive(Clone, Copy, Debug, Default)]
pub struct ProbeGate {
    pressed: Option<Route>,
    last_press: u64,
    last_used_post_mute_ns: u64,
    previous_position: Option<i64>,
    previous_ns: Option<u64>,
    stable_since_ns: Option<u64>,
    observation_context: Option<(HostFormat, Route, u32)>,
    stopped_frames: u32,
    silent_frames: u32,
    last_stop: Option<Withhold>,
}

impl ProbeGate {
    /// A strictly new, explicit local request; no block can arm the gate.
    pub fn press(&mut self, request: u64, route: Route) -> bool {
        if request <= self.last_press || !route.valid() || self.pressed.is_some() {
            return false;
        }
        self.last_press = request;
        self.pressed = Some(route);
        self.last_stop = None;
        true
    }

    pub fn stop(&mut self) {
        self.withhold(Withhold::UserStopped);
        self.reset_observation();
    }

    pub(crate) fn stop_exact(&mut self, route: Route) -> bool {
        if self.pressed != Some(route) {
            return false;
        }
        self.stop();
        true
    }

    pub fn finish_exact(&mut self, route: Route) -> bool {
        if self.pressed != Some(route) {
            return false;
        }
        self.pressed = None;
        self.reset_observation();
        true
    }

    pub(crate) fn owning_signal_press(&self, route: Route) -> Option<u64> {
        (self.pressed == Some(route)).then_some(self.last_press)
    }

    pub fn last_stop(&self) -> Option<Withhold> {
        self.last_stop
    }

    pub fn block(&mut self, facts: BlockEvidence) -> Decision {
        self.block_with_proof(facts, PROVEN_FORMATS.contains(&facts.host))
    }

    pub(crate) fn qualified_block(
        &mut self,
        facts: BlockEvidence,
        admission: &qualification::ApprovedProbeRoute,
        observed: qualification::ProbeCallbackFormat,
    ) -> Decision {
        let qualified = observed.format.wrapper == facts.host.wrapper
            && observed.format.rate_hz == facts.sample_rate
            && observed.format.callback_frames == facts.frames
            && facts
                .route
                .is_some_and(|route| admission.admits_pre(route, observed));
        self.block_with_proof(facts, qualified)
    }

    /// Collect the actual quiet/stopped history before any user press. A
    /// ready observation is not a mute receipt or permission to write.
    pub fn observe_qualified_before_press(
        &mut self,
        facts: BlockEvidence,
        admission: &qualification::ApprovedProbeRoute,
        observed: qualification::ProbeCallbackFormat,
    ) -> bool {
        if self.pressed.is_some()
            || self.qualified_block(facts, admission, observed)
                != Decision::PassThrough(Withhold::NotRequested)
        {
            return false;
        }
        let minimum = facts.sample_rate.div_ceil(2);
        self.stopped_frames >= minimum
            && self.silent_frames >= minimum
            && facts
                .callback_ns
                .zip(self.stable_since_ns)
                .is_some_and(|(now, since)| now.saturating_sub(since) >= 500_000_000)
    }

    fn reset_observation(&mut self) {
        self.previous_position = None;
        self.previous_ns = None;
        self.stable_since_ns = None;
        self.observation_context = None;
        self.stopped_frames = 0;
        self.silent_frames = 0;
    }

    fn withhold(&mut self, reason: Withhold) -> Decision {
        if self.pressed.take().is_some() {
            self.last_stop = Some(reason);
        }
        Decision::PassThrough(reason)
    }

    fn reject_and_reset(&mut self, reason: Withhold) -> Decision {
        self.reset_observation();
        self.withhold(reason)
    }

    fn block_with_proof(&mut self, facts: BlockEvidence, proven: bool) -> Decision {
        if !proven
            || !(8_000..=384_000).contains(&facts.sample_rate)
            || !(1..=4096).contains(&facts.frames)
        {
            return self.reject_and_reset(Withhold::StateUnknown);
        }
        match facts.transport {
            Transport::Playing => return self.reject_and_reset(Withhold::DawPlaying),
            Transport::Unknown => return self.reject_and_reset(Withhold::StateUnknown),
            Transport::Stopped => {}
        }
        match (facts.recording, facts.offline, facts.bypass) {
            (Some(true), _, _) => return self.reject_and_reset(Withhold::Recording),
            (_, Some(true), _) => return self.reject_and_reset(Withhold::Rendering),
            (_, _, Some(true)) => return self.reject_and_reset(Withhold::Bypassed),
            (Some(false), Some(false), Some(false)) => {}
            _ => return self.reject_and_reset(Withhold::StateUnknown),
        }
        let Some(position) = facts.position else {
            return self.reject_and_reset(Withhold::StateUnknown);
        };
        let Some(now) = facts.callback_ns.filter(|&time| time > 0) else {
            return self.reject_and_reset(Withhold::StateUnknown);
        };
        let Some(peak) = facts.input_peak.filter(|p| p.is_finite() && *p >= 0.0) else {
            return self.reject_and_reset(Withhold::StateUnknown);
        };
        if peak >= SILENCE_PEAK {
            return self.reject_and_reset(Withhold::InputActive);
        }
        let Some(route) = facts.route.filter(|route| route.valid()) else {
            return self.reject_and_reset(Withhold::NoPair);
        };
        if self.pressed.is_some_and(|expected| expected != route) {
            return self.reject_and_reset(Withhold::RouteChanged);
        }
        let context = (facts.host, route, facts.sample_rate);
        if let Some(previous) = self.observation_context {
            if previous != context {
                return self.reject_and_reset(Withhold::RouteChanged);
            }
        }
        self.observation_context = Some(context);
        let block_ns = u64::from(facts.frames) * 1_000_000_000 / u64::from(facts.sample_rate);
        if let Some(previous) = self.previous_ns.replace(now) {
            if now <= previous || now - previous > (block_ns * 4).max(100_000_000) {
                return self.reject_and_reset(Withhold::StateUnknown);
            }
        }
        self.stable_since_ns.get_or_insert(now);
        match self.previous_position.replace(position) {
            Some(previous) if previous != position => {
                return self.reject_and_reset(Withhold::RouteChanged);
            }
            None => return self.withhold(Withhold::StateUnknown),
            _ => {}
        }
        self.stopped_frames = self.stopped_frames.saturating_add(facts.frames);
        self.silent_frames = self.silent_frames.saturating_add(facts.frames);
        if self.pressed.is_none() {
            return Decision::PassThrough(Withhold::NotRequested);
        }
        if self.stopped_frames < facts.sample_rate.div_ceil(2)
            || now - self.stable_since_ns.unwrap_or(now) < 500_000_000
        {
            return self.withhold(Withhold::DawPlaying);
        }
        if self.silent_frames < facts.sample_rate.div_ceil(2) {
            return self.withhold(Withhold::InputActive);
        }
        // An old or reused "muted" report cannot authorize a new PRE block: each
        // one is spent by exactly one PRE block. A host under load may bring that
        // block late, so the age follows the same 100 ms as the callback gap above.
        // Two blocks alone are 2.7 ms at 64 frames.
        let recent_mute = |proof: PostMuteProof| {
            proof.route == route
                && proof.sample_rate == facts.sample_rate
                && proof.callback_ns > self.last_used_post_mute_ns
                && proof.callback_ns <= now
                && now - proof.callback_ns <= block_ns.saturating_mul(2).max(100_000_000)
        };
        let Some(proof) = facts.post_muted.filter(|&proof| recent_mute(proof)) else {
            return self.reject_and_reset(Withhold::NoPair);
        };
        self.last_used_post_mute_ns = proof.callback_ns;
        Decision::MayEmit
    }
}

#[cfg(test)]
mod tests;
