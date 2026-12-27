//! Owned frames for one published Spectrum history.
use crate::spectrum::SpectrumFrame;
use std::{collections::VecDeque, time::Instant};

pub const SPECTRUM_HISTORY_CAPACITY: usize = 8;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub(crate) struct SpectrumLapOrigin {
    pub(crate) origin: uuid::Uuid,
    pub(crate) lap: u64,
}

#[derive(Clone, Debug, Default)]
pub struct SpectrumHistory {
    frames: VecDeque<SpectrumFrame>,
    continuity: u64,
    continuity_start: i64,
    transport_lap: Option<u64>,
    lap_origin: Option<SpectrumLapOrigin>,
    /// When the newest window's last sample arrived, on the machine-wide clock.
    heard_ns: Option<u64>,
    // POST worker's observed rollback, local only. Never part of the exchange wire.
    pub(crate) local_cycle: Option<crate::spectrum_runtime::SpectrumCycle>,
    local_origin_epoch: Option<u64>,
    local_written_at: Option<Instant>,
}

// Equality remains measurement equality: local presentation identity is not in the wire format.
impl PartialEq for SpectrumHistory {
    fn eq(&self, other: &Self) -> bool {
        self.frames == other.frames
    }
}

impl SpectrumHistory {
    pub(crate) fn with_capacity() -> Self {
        Self {
            frames: VecDeque::with_capacity(SPECTRUM_HISTORY_CAPACITY),
            continuity: 0,
            continuity_start: 0,
            transport_lap: Some(0),
            lap_origin: None,
            heard_ns: None,
            local_cycle: None,
            local_origin_epoch: None,
            local_written_at: None,
        }
    }

    pub(crate) fn push(&mut self, frame: SpectrumFrame) -> bool {
        if !frame.has_valid_layout() {
            return false;
        }
        if self
            .frames
            .back()
            .is_some_and(|newest| frame.presentation_end_samples < newest.presentation_end_samples)
        {
            // Remains visible when the rollback point itself has already left the reader's view.
            self.transport_lap = Some(crate::spectrum_mid_side::next_mid_side_continuity());
        }
        if self.frames.back().is_some_and(|newest| {
            !newest.same_analysis_layout(&frame) || newest.generation != frame.generation
        }) {
            self.frames.clear();
        }
        if self.frames.back().is_none_or(|newest| {
            frame
                .presentation_end_samples
                .checked_sub(newest.presentation_end_samples)
                .is_none_or(|elapsed| !(0..=i64::from(frame.sample_rate / 20)).contains(&elapsed))
        }) {
            self.continuity = crate::spectrum_mid_side::next_mid_side_continuity();
            self.continuity_start = frame.presentation_end_samples;
        }
        if self.frames.len() == SPECTRUM_HISTORY_CAPACITY {
            self.frames.pop_front();
        }
        self.frames.push_back(frame);
        true
    }

    pub(crate) fn transport_lap(&self) -> Option<u64> {
        self.transport_lap
    }
    pub(crate) fn set_wire_transport_lap(&mut self, lap: Option<u64>) {
        self.transport_lap = lap;
    }

    pub(crate) fn lap_origin(&self) -> Option<SpectrumLapOrigin> {
        self.lap_origin
    }

    pub(crate) fn set_lap_origin(&mut self, lap: SpectrumLapOrigin) {
        self.transport_lap = (lap.lap != u64::MAX).then_some(lap.lap);
        self.lap_origin = self.transport_lap.map(|_| lap);
    }

    pub(crate) fn heard_ns(&self) -> Option<u64> {
        self.heard_ns
    }

    pub(crate) fn set_heard_ns(&mut self, heard: Option<u64>) {
        self.heard_ns = heard.filter(|ns| *ns != 0);
    }

    pub(crate) fn stamp_local_origin(&mut self, epoch: u64) {
        self.local_origin_epoch = Some(epoch);
    }

    pub(crate) fn local_origin_epoch(&self) -> Option<u64> {
        self.local_origin_epoch
    }

    pub(crate) fn stamp_local_publication(&mut self, written_at: Option<Instant>) {
        self.local_written_at = written_at;
    }

    pub(crate) fn local_written_at(&self) -> Option<Instant> {
        self.local_written_at
    }

    /// Presentation identity retained beyond the short recovery ring. Never a measurement value.
    pub fn continuity(&self) -> u64 {
        self.continuity
    }

    /// The local segment may be newer than an exact join waiting on PRE. A consumer must use
    /// the identity only for an endpoint inside this span, never lend it to an older segment.
    pub fn continuity_span(&self) -> Option<(i64, i64, u64)> {
        self.newest().map(|frame| {
            (
                self.continuity_start,
                frame.presentation_end_samples,
                self.continuity,
            )
        })
    }

    pub fn newest(&self) -> Option<&SpectrumFrame> {
        self.frames.back()
    }

    pub fn matching_presentation_end(
        &self,
        presentation_end_samples: i64,
    ) -> Option<&SpectrumFrame> {
        self.frames
            .iter()
            .rev()
            .find(|frame| frame.presentation_end_samples == presentation_end_samples)
    }

    pub fn frames(&self) -> impl DoubleEndedIterator<Item = &SpectrumFrame> + ExactSizeIterator {
        self.frames.iter()
    }
}
