//! LEVEL-only optional read. No writes to legacy comparison, Record, Reference, or BLIND.
use crate::meter_session::{TimeRawPoint, TimeSourceSpan, TimeWirePoint};
use crate::watch_playback_pass::w5::{
    meter_window::{W5MeterIdentity, W5MeterWindow, W5MeterWindows},
    pcm_shape_seal::PcmWindowSeal,
    W5Binding,
};
use serde::{Deserialize, Serialize};
use std::time::{Duration, Instant};

pub const MAX_POINTS: usize = 32;

#[derive(Clone, Copy, Debug, Deserialize, Serialize, PartialEq, Eq)]
#[serde(deny_unknown_fields)]
struct W5ExactWindow {
    project_begin: i64,
    processing_begin: i64,
    processing_end: i64,
}

impl W5ExactWindow {
    fn from_meter(window: W5MeterWindow, endpoint: i64) -> Option<Self> {
        (window.project_end == endpoint).then_some(Self {
            project_begin: window.start.project_start,
            processing_begin: window.start.pre_processing_start,
            processing_end: window.pre_processing_end,
        })
    }

    fn valid(self, endpoint: i64, frames: i64) -> bool {
        frames > 0
            && endpoint.checked_sub(self.project_begin) == Some(frames)
            && self.processing_end.checked_sub(self.processing_begin) == Some(frames)
    }
}

#[derive(Clone, Copy, Debug, Deserialize, Serialize, PartialEq)]
#[serde(deny_unknown_fields)]
pub struct W5LevelPoint {
    span: TimeSourceSpan,
    run: u64,
    observed: u64,
    endpoint: i64,
    pre_owner: [u64; 2],
    pre_generation: u64,
    #[serde(default, skip_serializing_if = "is_zero")]
    pre_pdc_generation: u64,
    short: Option<W5ExactWindow>,
    long: Option<W5ExactWindow>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    short_seal: Option<PcmWindowSeal>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    long_seal: Option<PcmWindowSeal>,
    values: [Option<f64>; 4],
}

fn is_zero(value: &u64) -> bool {
    *value == 0
}

impl W5LevelPoint {
    fn from_meter(wire: TimeWirePoint, windows: W5MeterWindows) -> Option<(Self, W5MeterIdentity)> {
        let endpoint = wire.endpoint?;
        let identity = windows.short_400ms.or(windows.long_3s)?.start.identity;
        if !wire.usable
            || wire.clock != crate::CaptureClockSource::ProjectTimeline as u8
            || identity.rate != wire.span.sample_rate
            || identity.channels != u32::from(wire.span.channels)
            || windows
                .short_400ms
                .zip(windows.long_3s)
                .is_some_and(|(a, b)| a.start.identity != b.start.identity)
        {
            return None;
        }
        let finite = |value: Option<f64>| value.filter(|value| value.is_finite());
        let point = Self {
            span: wire.span,
            run: wire.run,
            observed: wire.observed,
            endpoint,
            pre_owner: identity.pre_owner,
            pre_generation: identity.pre_run,
            pre_pdc_generation: identity.pre_pdc_generation,
            short: windows
                .short_400ms
                .and_then(|window| W5ExactWindow::from_meter(window, endpoint)),
            long: windows
                .long_3s
                .and_then(|window| W5ExactWindow::from_meter(window, endpoint)),
            short_seal: windows.short_seal,
            long_seal: windows.long_seal,
            values: [
                finite(wire.values[0]),
                finite(wire.values[1]),
                finite(wire.values[2]),
                finite(wire.crest),
            ],
        };
        point.valid().then_some((point, identity))
    }

    pub fn from_pre(wire: TimeWirePoint, windows: W5MeterWindows) -> Option<Self> {
        let (point, identity) = Self::from_meter(wire, windows)?;
        identity.selected_post.is_none().then_some(point)
    }

    pub fn same_observation(&self, point: &TimeWirePoint) -> bool {
        self.span == point.span
            && self.run == point.run
            && self.observed == point.observed
            && Some(self.endpoint) == point.endpoint
    }

    pub fn same_run(&self, other: &Self) -> bool {
        self.span == other.span
            && self.run == other.run
            && self.pre_owner == other.pre_owner
            && self.pre_generation == other.pre_generation
            && self.pre_pdc_generation == other.pre_pdc_generation
    }

    pub fn observed(&self) -> u64 {
        self.observed
    }

    fn valid(&self) -> bool {
        let cell = (i64::from(self.span.sample_rate) + 5) / 10;
        self.span.valid()
            && matches!(self.span.channels, 1 | 2)
            && self.run != 0
            && self.observed != 0
            && self.pre_generation != 0
            && !self.pre_owner.contains(&0)
            && (self.short.is_some() || self.long.is_some())
            && self
                .short
                .is_none_or(|window| window.valid(self.endpoint, cell * 4))
            && self
                .long
                .is_none_or(|window| window.valid(self.endpoint, cell * 30))
            && self.values.iter().flatten().all(|value| value.is_finite())
    }
}

#[derive(Clone, Copy)]
pub struct W5LevelDelta {
    pub values: [Option<f64>; 4],
    pub binding: W5Binding,
    pub post_ticket: u64,
    pub post_span: TimeSourceSpan,
    pub post_run: u64,
    pub pre_generation: u64,
    pub pre_pdc_generation: u64,
    pub post_pdc_generation: u64,
    pub post_observed: u64,
    pub project_endpoint: i64,
    pub completed: Instant,
}

impl W5LevelDelta {
    pub fn remaining(&self, now: Instant) -> Duration {
        crate::meter_session::time_observation::TIME_COMPARISON_TTL
            .saturating_sub(now.saturating_duration_since(self.completed))
    }
}

/// Only positively identified, current observations with equal full windows may be subtracted.
/// The producer and receiver still have to bind both sides to the exact live selection.
pub fn current(
    pre: &[W5LevelPoint],
    pre_latest: &TimeWirePoint,
    measured: &(TimeRawPoint, W5MeterWindows),
    post_latest: &TimeRawPoint,
    expected_binding: W5Binding,
    expected_ticket: u64,
    now: Instant,
) -> Option<W5LevelDelta> {
    let (raw, windows) = measured;
    if raw.wire != post_latest.wire
        || raw.completed != post_latest.completed
        || post_latest.comparison_remaining(now).is_zero()
        || pre.len() > MAX_POINTS
    {
        return None;
    }
    let (post, identity) = W5LevelPoint::from_meter(raw.wire, *windows)?;
    let (bound, ticket) = identity.selected_post?;
    if bound != expected_binding
        || ticket != expected_ticket
        || ticket == 0
        || bound.pre_owner != post.pre_owner
        || bound.rate != post.span.sample_rate
        || bound.channels != u32::from(post.span.channels)
    {
        return None;
    }
    let peer = pre.last()?;
    if !pre_latest.usable
        || pre_latest.clock != crate::CaptureClockSource::ProjectTimeline as u8
        || !peer.same_observation(pre_latest)
        || peer.pre_owner != post.pre_owner
        || peer.pre_generation != post.pre_generation
        || peer.pre_pdc_generation != post.pre_pdc_generation
        || (post.pre_pdc_generation == 0) != (identity.post_pdc_generation == 0)
        || peer.span.channels != post.span.channels
        || peer.span.sample_rate != post.span.sample_rate
        || !pre
            .iter()
            .all(|point| point.valid() && point.same_run(peer))
        || !pre
            .windows(2)
            .all(|pair| pair[0].observed < pair[1].observed)
    {
        return None;
    }
    let unique_value = |index: usize, long: bool| {
        let wanted = (if long { post.long } else { post.short })?;
        let mut matches = pre.iter().filter(|candidate| {
            candidate.endpoint == post.endpoint
                && (if long {
                    candidate.long
                } else {
                    candidate.short
                }) == Some(wanted)
        });
        let point = matches.next()?;
        if matches.next().is_some() {
            return None;
        }
        // An actual strict full-window counter-proof may veto a qualified host interval.
        // No match, quiet samples, a nonlinear FX, or no valid adjacent frame cannot select
        // another aperture, and do not independently disprove the positively qualified host.
        let (peer_seal, local_seal) = if long {
            (point.long_seal, post.long_seal)
        } else {
            (point.short_seal, post.short_seal)
        };
        if post.pre_pdc_generation != 0
            && peer_seal
                .zip(local_seal)
                .is_some_and(|(a, b)| a.contradicts(b))
        {
            return None;
        }
        let delta = post.values[index]? - point.values[index]?;
        delta.is_finite().then_some(delta)
    };
    let values = [
        unique_value(0, false),
        unique_value(1, true),
        unique_value(2, false),
        unique_value(3, false),
    ];
    values.iter().any(Option::is_some).then_some(W5LevelDelta {
        values,
        binding: bound,
        post_ticket: ticket,
        post_span: post.span,
        post_run: post.run,
        pre_generation: post.pre_generation,
        pre_pdc_generation: post.pre_pdc_generation,
        post_pdc_generation: identity.post_pdc_generation,
        post_observed: post.observed,
        project_endpoint: post.endpoint,
        completed: post_latest.completed,
    })
}

#[cfg(test)]
#[path = "w5_level_reader_tests.rs"]
mod tests;
