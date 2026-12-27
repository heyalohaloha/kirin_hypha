//! Original, unaggregated TIME facts. Owned only by the non-RT Meter Session.
use std::collections::VecDeque;
use std::num::NonZeroU8;
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::Arc;
use std::time::{Duration, Instant};

use crate::pass_facts::{PassFacts, PassPoint};
use serde::{Deserialize, Serialize};

pub const TIME_RAW_CAPACITY: usize = 64;
pub const TIME_CURRENT_TTL: Duration = Duration::from_millis(400);
/// Matched LEVEL/TIME facts may bridge PRE publication lag within the same live run.
pub const TIME_COMPARISON_TTL: Duration = Duration::from_millis(1000);
pub const TIME_VALUE_COUNT: usize = 6;
pub const TIME_PSR: usize = 3;

#[path = "pair_timing.rs"]
pub mod pair_timing;
pub use pair_timing::PairTiming;

/// Measurement thread only: the timing evidence of one complete cell.
pub(super) fn pair_timing(interleaved: &[f64], channels: usize) -> PairTiming {
    PairTiming::measure(interleaved, channels)
}

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq, Serialize, Deserialize)]
pub struct TimeSourceSpan {
    pub epoch: u64,
    pub incarnation: u64,
    pub generation: u64,
    pub token: u64,
    pub sample_rate: u32,
    pub channels: u8,
}

impl TimeSourceSpan {
    pub fn valid(self) -> bool {
        self.epoch != 0
            && self.incarnation != 0
            && self.generation != 0
            && self.token != 0
            && self.sample_rate != 0
            && matches!(self.channels, 1 | 2 | 6)
    }
}

/// Optional continuous endpoint in the internal TIME exchange, not Watch v2/link.
#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub struct TimeAuxiliaryClock {
    endpoint: i64,
    source: NonZeroU8,
}

const _: () = assert!(std::mem::size_of::<Option<TimeAuxiliaryClock>>() <= 16);

impl TimeAuxiliaryClock {
    pub(crate) fn new(source: crate::AuxiliaryClockSource, endpoint: i64) -> Option<Self> {
        Some(Self {
            endpoint,
            source: NonZeroU8::new(source as u8)?,
        })
    }

    fn offset_from(self, pre: Self) -> Option<i128> {
        (self.source == pre.source).then_some(i128::from(self.endpoint) - i128::from(pre.endpoint))
    }
}

fn decode_time_auxiliary<'de, D>(input: D) -> Result<Option<TimeAuxiliaryClock>, D::Error>
where
    D: serde::Deserializer<'de>,
{
    // Treat a missing or unrecognized source as absent, not as authority for a join.
    #[derive(Deserialize)]
    struct Wire {
        endpoint: i64,
        source: u8,
    }
    let raw = Option::<Wire>::deserialize(input)?;
    Ok(raw.and_then(|raw| {
        TimeAuxiliaryClock::new(
            crate::AuxiliaryClockSource::from_abi(raw.source),
            raw.endpoint,
        )
    }))
}

#[derive(Clone, Copy, Debug, PartialEq, Serialize, Deserialize)]
pub struct TimeWirePoint {
    pub span: TimeSourceSpan,
    pub run: u64,
    pub observed: u64,
    pub endpoint: Option<i64>,
    pub clock: u8,
    pub usable: bool,
    #[serde(
        default,
        skip_serializing_if = "Option::is_none",
        deserialize_with = "decode_time_auxiliary"
    )]
    pub auxiliary: Option<TimeAuxiliaryClock>,
    /// Complete input coverage in this clock run; absent older publications cannot prove windows.
    #[serde(default)]
    pub continuous_frames: u64,
    #[serde(default)]
    pub latency_known: bool,
    /// First producer position in this clock definition, retained across local reset/pause.
    /// A common publication grid cannot prove away a different unreported node-clock offset.
    #[serde(default)]
    pub clock_origin: Option<i64>,
    /// Latest host transport start in the same output-presentation coordinates.
    #[serde(default)]
    pub playback_start: Option<i64>,
    /// LEVEL CREST at the same 400 ms aperture; not an extra TIME ABI value.
    #[serde(default)]
    pub crest: Option<f64>,
    /// Which passage of the audio this is. Absent from an older PRE and from an offline render.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub pass: Option<PassFacts>,
    /// 5 ms level steps and the peak position inside this cell. Evidence for an unreported
    /// PRE/POST delay only; a point without it cannot prove or disprove one.
    #[serde(default, skip_serializing_if = "PairTiming::is_absent")]
    pub timing: PairTiming,
    /// M, S, TP, PSR, PLR, CORR, all at this complete 100 ms boundary.
    pub values: [Option<f64>; TIME_VALUE_COUNT],
}

impl TimeWirePoint {
    pub fn valid(self, span: TimeSourceSpan) -> bool {
        self.span == span
            && span.valid()
            && self.run != 0
            && self.observed != 0
            && self.values.into_iter().flatten().all(f64::is_finite)
            && self.crest.is_none_or(f64::is_finite)
            && self.timing.valid()
            && self.clock <= 2
            && (!self.usable || self.clock == 0 || self.endpoint.is_some())
    }

    /// The whole audio window behind one value, in frames. `None`: not a windowed value.
    pub(crate) fn window_frames(self, metric: usize) -> Option<u64> {
        let milliseconds = match metric {
            0 | 2 => 400,
            1 | 3 | 5 => 3000,
            _ => return None,
        };
        (self.span.sample_rate != 0)
            .then(|| (u64::from(self.span.sample_rate) * milliseconds).div_ceil(1000))
    }

    pub fn window_proven(self, metric: usize) -> bool {
        // LEVEL/TIME retain the host-clock pairing contract even when the optional
        // presentation-latency callback is absent. Aperture coverage is still mandatory.
        self.window_frames(metric)
            .is_some_and(|frames| self.continuous_frames >= frames)
    }

    pub fn exact_key(self) -> Option<(u8, i64)> {
        (self.usable && matches!(self.clock, 1 | 2)).then_some((self.clock, self.endpoint?))
    }

    pub(crate) fn auxiliary_source(self) -> Option<u8> {
        self.auxiliary.map(|clock| clock.source.get())
    }

    pub(crate) fn auxiliary_offset_from(self, pre: Self) -> Option<i128> {
        self.auxiliary
            .zip(pre.auxiliary)
            .and_then(|(post, pre)| post.offset_from(pre))
    }

    pub(crate) fn comparison_clock_proven(self, other: Self) -> bool {
        self.clock == other.clock
            && matches!(self.clock, 1 | 2)
            && ((self.latency_known && other.latency_known)
                || self
                    .clock_origin
                    .zip(other.clock_origin)
                    .is_some_and(|(a, b)| a == b)
                || self
                    .playback_start
                    .zip(other.playback_start)
                    .is_some_and(|(a, b)| a == b))
    }
}

#[derive(Clone, Debug)]
pub struct TimeRawPoint {
    pub wire: TimeWirePoint,
    /// Never serialized or replaced by IO/poll/rejoin time; only the local original is used.
    pub completed: Instant,
}

impl TimeRawPoint {
    pub fn remaining(&self, now: Instant) -> Duration {
        TIME_CURRENT_TTL.saturating_sub(now.saturating_duration_since(self.completed))
    }

    pub fn comparison_remaining(&self, now: Instant) -> Duration {
        TIME_COMPARISON_TTL.saturating_sub(now.saturating_duration_since(self.completed))
    }
}

pub(super) struct TimeObservations {
    pub(super) token: Arc<AtomicU64>,
    points: VecDeque<TimeRawPoint>,
    clock_definition: Option<(crate::CaptureClockSource, crate::PresentationLatencySamples)>,
    clock_origin: Option<i64>,
    /// Unlike `points`, these outlive a position jump: a late publication still names its lap.
    passes: VecDeque<PassPoint>,
    heard: u64,
}

impl TimeObservations {
    pub(super) fn new() -> Self {
        Self {
            token: Arc::new(AtomicU64::new(next_token())),
            points: VecDeque::with_capacity(TIME_RAW_CAPACITY),
            clock_definition: None,
            clock_origin: None,
            passes: VecDeque::with_capacity(TIME_RAW_CAPACITY),
            heard: 0,
        }
    }

    /// Every observation, complete or not. `observed` is its endpoint on the session's own count.
    pub(super) fn note_passage(
        &mut self,
        observed: u64,
        clock: &crate::meter_clock::MeterObservationClock,
    ) -> Option<PassFacts> {
        self.heard = self.heard.saturating_add(clock.frames);
        let facts = PassFacts {
            at: clock.heard?.ns,
            run: clock.continuous_frames,
            heard: self.heard,
            returned: clock.returned,
        };
        if self.passes.len() == TIME_RAW_CAPACITY {
            self.passes.pop_front();
        }
        self.passes.push_back(PassPoint { observed, facts });
        Some(facts)
    }

    pub(super) fn passes(&self) -> Vec<PassPoint> {
        self.passes.iter().copied().collect()
    }

    /// Input was lost: no window may reach across it.
    pub(super) fn cut_heard(&mut self) {
        self.heard = 0;
    }

    pub(super) fn latest(&self) -> Option<&TimeRawPoint> {
        self.points.back()
    }

    pub(super) fn push(&mut self, wire: TimeWirePoint, completed: Instant) {
        if self.points.len() == TIME_RAW_CAPACITY {
            self.points.pop_front();
        }
        self.points.push_back(TimeRawPoint { wire, completed });
    }

    pub(super) fn note_clock(&mut self, clock: crate::MeterClockStart) {
        let definition = (clock.source, clock.presentation_latency);
        if self.clock_definition != Some(definition) {
            self.clock_definition = Some(definition);
            self.clock_origin = None;
        }
        if clock.epoch.is_some() && clock.source != crate::CaptureClockSource::Unknown {
            self.clock_origin = self.clock_origin.or(clock.position_samples);
        }
    }

    pub(super) fn clock_origin(&self) -> Option<i64> {
        self.clock_origin
    }

    pub(super) fn reset(&mut self) {
        self.token.store(next_token(), Ordering::Release);
        self.points.clear();
        self.passes.clear();
        self.heard = 0;
    }

    pub(super) fn tail(&self, capacity: usize) -> Vec<TimeRawPoint> {
        self.points
            .iter()
            .skip(
                self.points
                    .len()
                    .saturating_sub(capacity.min(TIME_RAW_CAPACITY)),
            )
            .cloned()
            .collect()
    }

    pub(super) fn latest_observed(&self) -> Option<u64> {
        self.points.back().map(|point| point.wire.observed)
    }

    /// A clock boundary retires current facts, while the same source's history survives.
    pub(super) fn retire_current(&mut self) {
        self.points.clear();
    }

    pub(super) fn retire_other_run(&mut self, run: Option<u64>) {
        if self
            .points
            .back()
            .is_some_and(|point| Some(point.wire.run) != run)
        {
            self.retire_current();
        }
    }
}

fn next_token() -> u64 {
    static NEXT: AtomicU64 = AtomicU64::new(1);
    NEXT.fetch_add(1, Ordering::Relaxed)
}
