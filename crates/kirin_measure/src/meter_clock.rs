//! Maps the Meter Session's fixed 100 ms observations back to DAW presentation sample time.

use std::collections::VecDeque;
#[path = "meter_publication_grid.rs"]
mod publication_grid;

use crate::pass_facts::HeardAt;
use crate::{
    AuxiliaryClockSamples, AuxiliaryClockSource, CaptureClockSource, PresentationLatencySamples,
};

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
#[repr(u8)]
pub(crate) enum ClockRunOrigin {
    Initial = 1,
    AfterPause = 2,
    ClockDiscontinuity = 3,
}

#[derive(Debug, Clone, Copy, Default, PartialEq, Eq)]
pub struct MeterClockStart {
    pub playback_start: Option<i64>,
    pub position_samples: Option<i64>,
    pub epoch: Option<u64>,
    pub source: CaptureClockSource,
    pub auxiliary: AuxiliaryClockSamples,
    pub presentation_latency: PresentationLatencySamples,
    /// When the first frame arrived. Evidence of the passage only, never a position.
    pub heard: Option<HeardAt>,
}

impl MeterClockStart {
    pub fn unknown() -> Self {
        Self::default()
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub(crate) struct MeterObservationClock {
    pub playback_start: Option<i64>,
    pub continuous_frames: u64,
    pub run_id: u64,
    pub run_origin: ClockRunOrigin,
    pub timeline_endpoint_samples: Option<i64>,
    pub timeline_source: CaptureClockSource,
    pub auxiliary_endpoint_samples: Option<i64>,
    pub auxiliary_source: AuxiliaryClockSource,
    pub presentation_latency: PresentationLatencySamples,
    /// When the last frame arrived, and how far the position returned where this run began.
    pub heard: Option<HeardAt>,
    pub returned: u64,
    /// The length of this observation.
    pub frames: u64,
    /// False only when one observation straddles incompatible clock runs.
    pub usable_for_history: bool,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
enum ClockKind {
    Unknown,
    Exact {
        epoch: u64,
        source: CaptureClockSource,
        auxiliary_source: AuxiliaryClockSource,
        presentation_latency: PresentationLatencySamples,
    },
}

#[derive(Debug, Clone, Copy)]
struct PendingSpan {
    playback_start: Option<i64>,
    remaining_frames: u64,
    next_position_samples: Option<i64>,
    next_auxiliary_samples: Option<i64>,
    next_heard: Option<HeardAt>,
    returned: u64,
    kind: ClockKind,
    run_id: u64,
    run_origin: ClockRunOrigin,
}

#[derive(Debug, Clone, Copy)]
struct LastInputClock {
    playback_start: Option<i64>,
    run_frames: u64,
    end_position_samples: Option<i64>,
    end_auxiliary_samples: Option<i64>,
    returned: u64,
    kind: ClockKind,
    run_id: u64,
    run_origin: ClockRunOrigin,
}

pub(crate) struct MeterClockTracker {
    pending: VecDeque<PendingSpan>,
    last_input: Option<LastInputClock>,
    next_run_id: u64,
    paused_boundary: bool,
    consumed_run: u64,
    continuous_frames: u64,
}

impl MeterClockTracker {
    pub fn new() -> Self {
        Self {
            pending: VecDeque::new(),
            last_input: None,
            next_run_id: 1,
            paused_boundary: false,
            consumed_run: 0,
            continuous_frames: 0,
        }
    }

    pub fn push_span(&mut self, frames: u64, start: MeterClockStart) {
        if frames == 0 {
            return;
        }
        let exact = start
            .position_samples
            .zip(start.epoch)
            .and_then(|(position, epoch)| {
                (start.source != CaptureClockSource::Unknown).then_some((position, epoch))
            });
        let (position, kind) = exact.map_or((None, ClockKind::Unknown), |(position, epoch)| {
            (
                Some(position),
                ClockKind::Exact {
                    epoch,
                    source: start.source,
                    auxiliary_source: start.auxiliary.source,
                    presentation_latency: start.presentation_latency,
                },
            )
        });
        let continuation = self.last_input.is_some_and(|last| {
            last.kind == kind
                // A transport restart also cuts a window when the timeline resumes at its old endpoint.
                && last.playback_start == start.playback_start
                && match kind {
                    ClockKind::Unknown => true,
                    ClockKind::Exact { .. } => {
                        last.end_position_samples == position
                            && last.end_auxiliary_samples == start.auxiliary.samples
                    }
                }
        });
        let (run_id, run_origin) = if continuation {
            (
                self.last_input.map_or(1, |last| last.run_id),
                self.last_input
                    .map_or(ClockRunOrigin::Initial, |last| last.run_origin),
            )
        } else {
            let id = self.next_run_id;
            self.next_run_id = self.next_run_id.wrapping_add(1).max(1);
            let origin = if self.paused_boundary {
                ClockRunOrigin::AfterPause
            } else if id == 1 {
                ClockRunOrigin::Initial
            } else {
                ClockRunOrigin::ClockDiscontinuity
            };
            (id, origin)
        };
        self.paused_boundary = false;
        // Below 0.4 s the stamps of two sides, a device buffer apart, cannot tell passes apart.
        let revisit = start.heard.map_or(0, |at| u64::from(at.rate) * 2 / 5);
        let returned = self.last_input.map_or(0, |last| {
            if continuation {
                last.returned
            } else {
                last.end_position_samples
                    .zip(position)
                    .and_then(|(from, to)| u64::try_from(from.checked_sub(to)?).ok())
                    // A short excursion elsewhere ends sooner than the distance it came back.
                    .map_or(0, |back| back.min(last.run_frames.max(revisit)))
            }
        });
        let end_position_samples = position.and_then(|value| {
            i64::try_from(frames)
                .ok()
                .and_then(|frames| value.checked_add(frames))
        });
        let end_auxiliary_samples = start.auxiliary.samples.and_then(|value| {
            i64::try_from(frames)
                .ok()
                .and_then(|frames| value.checked_add(frames))
        });
        self.pending.push_back(PendingSpan {
            playback_start: start.playback_start,
            remaining_frames: frames,
            next_position_samples: position,
            next_auxiliary_samples: start.auxiliary.samples,
            next_heard: start.heard,
            returned,
            kind,
            run_id,
            run_origin,
        });
        let before = self.last_input.filter(|_| continuation);
        self.last_input = Some(LastInputClock {
            playback_start: start.playback_start,
            run_frames: before
                .map_or(0, |last| last.run_frames)
                .saturating_add(frames),
            end_position_samples,
            end_auxiliary_samples,
            returned,
            kind,
            run_id,
            run_origin,
        });
    }

    /// The next DSP segment may cross callback spans in the same clock run, but must end at
    /// a content-grid boundary or before a provenance transition. This is only a processing
    /// boundary; it does not grant comparison authority to the clock source.
    pub fn frames_to_content_boundary(&self, maximum: u64, step: u64) -> u64 {
        let Some(first) = self.pending.front() else {
            return maximum;
        };
        let mut same_run = 0_u64;
        for span in &self.pending {
            if span.run_id != first.run_id || span.kind != first.kind {
                break;
            }
            same_run = same_run.saturating_add(span.remaining_frames);
            if same_run >= maximum {
                break;
            }
        }
        let grid = first.next_auxiliary_samples.and_then(|auxiliary| {
            let step = i64::try_from(step).ok().filter(|step| *step > 0)?;
            let remainder = auxiliary.rem_euclid(step);
            u64::try_from(if remainder == 0 {
                step
            } else {
                step - remainder
            })
            .ok()
        });
        maximum.min(same_run).min(grid.unwrap_or(maximum)).max(1)
    }

    /// Input provenance advances before the next complete measurement slot.
    pub fn current_input_run(&self) -> Option<u64> {
        self.last_input.map(|input| input.run_id)
    }

    pub fn consume_observation(&mut self, frames: u64) -> MeterObservationClock {
        let mut remaining = frames;
        let mut playback_start = None;
        let mut run_id = None;
        let mut run_origin = None;
        let mut kind = None;
        let mut compatible = frames > 0;
        let mut timeline_endpoint_samples = None;
        let mut auxiliary_endpoint_samples = None;
        let mut heard = None;
        let mut returned = 0;

        while remaining > 0 {
            let Some(front) = self.pending.front_mut() else {
                compatible = false;
                break;
            };
            if run_id.is_some_and(|id| id != front.run_id)
                || kind.is_some_and(|value| value != front.kind)
            {
                compatible = false;
            }
            if playback_start.is_some_and(|start| start != front.playback_start) {
                compatible = false;
            }
            playback_start.get_or_insert(front.playback_start);
            run_id.get_or_insert(front.run_id);
            run_origin.get_or_insert(front.run_origin);
            kind.get_or_insert(front.kind);
            let consumed = remaining.min(front.remaining_frames);
            if self.consumed_run != front.run_id {
                self.consumed_run = front.run_id;
                self.continuous_frames = 0;
            }
            self.continuous_frames = self.continuous_frames.saturating_add(consumed);
            if let Some(position) = front.next_position_samples {
                timeline_endpoint_samples = i64::try_from(consumed)
                    .ok()
                    .and_then(|frames| position.checked_add(frames));
                front.next_position_samples = timeline_endpoint_samples;
            } else {
                timeline_endpoint_samples = None;
            }
            if let Some(position) = front.next_auxiliary_samples {
                auxiliary_endpoint_samples = i64::try_from(consumed)
                    .ok()
                    .and_then(|frames| position.checked_add(frames));
                front.next_auxiliary_samples = auxiliary_endpoint_samples;
            } else {
                auxiliary_endpoint_samples = None;
            }
            heard = front.next_heard.and_then(|heard| heard.after(consumed));
            front.next_heard = heard;
            returned = front.returned;
            front.remaining_frames -= consumed;
            remaining -= consumed;
            if front.remaining_frames == 0 {
                self.pending.pop_front();
            }
        }

        MeterObservationClock {
            playback_start: compatible.then_some(playback_start).flatten().flatten(),
            continuous_frames: if compatible && remaining == 0 {
                self.continuous_frames
            } else {
                0
            },
            run_id: run_id.unwrap_or(0),
            run_origin: run_origin.unwrap_or(ClockRunOrigin::Initial),
            timeline_endpoint_samples: compatible.then_some(timeline_endpoint_samples).flatten(),
            timeline_source: if compatible {
                match kind {
                    Some(ClockKind::Exact { source, .. }) => source,
                    _ => CaptureClockSource::Unknown,
                }
            } else {
                CaptureClockSource::Unknown
            },
            auxiliary_endpoint_samples: compatible.then_some(auxiliary_endpoint_samples).flatten(),
            auxiliary_source: if compatible {
                match kind {
                    Some(ClockKind::Exact {
                        auxiliary_source, ..
                    }) => auxiliary_source,
                    _ => AuxiliaryClockSource::Unknown,
                }
            } else {
                AuxiliaryClockSource::Unknown
            },
            presentation_latency: if compatible {
                match kind {
                    Some(ClockKind::Exact {
                        presentation_latency,
                        ..
                    }) => presentation_latency,
                    _ => PresentationLatencySamples::default(),
                }
            } else {
                PresentationLatencySamples::default()
            },
            heard: heard.filter(|_| remaining == 0),
            returned,
            frames,
            usable_for_history: compatible && remaining == 0,
        }
    }

    pub fn reset(&mut self) {
        self.pending.clear();
        self.last_input = None;
        self.next_run_id = 1;
        self.paused_boundary = false;
        self.consumed_run = 0;
        self.continuous_frames = 0;
    }

    /// The old partial observation is explicitly discarded when input is missing.
    pub(crate) fn discard_gap(&mut self) {
        self.pending.clear();
        self.last_input = None;
        self.paused_boundary = false;
    }

    /// The next input has a different declared clock/position from the old span.
    /// An unknown clock continuing unknown is not evidence of a gap.
    pub(crate) fn next_input_discontinuous(&self, start: MeterClockStart) -> bool {
        let Some(last) = self.last_input else {
            return false;
        };
        let exact = start
            .position_samples
            .zip(start.epoch)
            .filter(|_| start.source != CaptureClockSource::Unknown);
        let (position, kind) = exact.map_or((None, ClockKind::Unknown), |(position, epoch)| {
            (
                Some(position),
                ClockKind::Exact {
                    epoch,
                    source: start.source,
                    auxiliary_source: start.auxiliary.source,
                    presentation_latency: start.presentation_latency,
                },
            )
        });
        last.kind != kind
            || last.playback_start != start.playback_start
            || (matches!(kind, ClockKind::Exact { .. })
                && (last.end_position_samples != position
                    || last.end_auxiliary_samples != start.auxiliary.samples))
    }

    /// Stop/resume is a provenance boundary, not a reset of session statistics.
    /// Keep queued partial observations so their mixed windows are rejected when consumed.
    pub fn break_continuity(&mut self) {
        self.last_input = None;
        self.paused_boundary = true;
    }
}

#[cfg(test)]
#[path = "meter_clock_tests.rs"]
mod tests;

#[cfg(test)]
#[path = "meter_clock_transport_start_tests.rs"]
mod transport_start_tests;
