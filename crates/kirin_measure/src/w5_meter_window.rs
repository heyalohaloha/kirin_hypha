//! Ledger for *accepted* active-slice evidence and *observed* measurement frames.
//! This is Meter-thread state, never used by the Audio Thread.
use super::{
    pcm_shape_seal::{CellSeals, PcmWindowSeal},
    W5Binding,
};
use std::collections::VecDeque;

const MAX_PENDING_SPANS: usize = 128;

#[derive(Clone, Copy, PartialEq, Eq)]
pub struct W5MeterIdentity {
    pub pre_owner: [u64; 2],
    pub pre_run: u64,
    pub pre_pdc_generation: u64,
    pub post_pdc_generation: u64,
    /// PRE has no POST binding. POST must retain the exact selected binding and fence.
    pub selected_post: Option<(W5Binding, u64)>,
    pub local_ring: u64,
    pub local_capture_epoch: u64,
    pub local_run: u64,
    pub local_clock_revision: u64,
    pub local_format_generation: u64,
    pub rate: u32,
    pub channels: u32,
}

#[derive(Clone, Copy)]
pub struct W5ActiveSpan {
    pub identity: W5MeterIdentity,
    pub project_start: i64,
    pub pre_processing_start: i64,
}

impl W5ActiveSpan {
    fn advanced(self, frames: u64) -> Option<Self> {
        let frames = i64::try_from(frames).ok()?;
        Some(Self {
            project_start: self.project_start.checked_add(frames)?,
            pre_processing_start: self.pre_processing_start.checked_add(frames)?,
            ..self
        })
    }

    fn accompanies(self, start: Self) -> bool {
        self.identity == start.identity
            && self.project_start == start.project_start
            && self.pre_processing_start == start.pre_processing_start
    }
}

#[derive(Clone, Copy)]
struct Span {
    frames: u64,
    proof: Option<W5ActiveSpan>,
}

impl Span {
    const EMPTY: Self = Self {
        frames: 0,
        proof: None,
    };

    fn can_extend(self, next: Option<W5ActiveSpan>) -> bool {
        match (self.proof, next) {
            (None, None) => true,
            (Some(current), Some(next)) => current
                .advanced(self.frames)
                .is_some_and(|end| end.accompanies(next)),
            _ => false,
        }
    }

    fn shortened(self, remove: u64) -> Self {
        Self {
            frames: self.frames - remove,
            proof: self.proof.and_then(|proof| proof.advanced(remove)),
        }
    }
}

#[derive(Clone, Copy)]
pub struct W5MeterWindow {
    pub start: W5ActiveSpan,
    pub project_end: i64,
    pub pre_processing_end: i64,
}

#[derive(Clone, Copy, Default)]
pub struct W5MeterWindows {
    pub short_400ms: Option<W5MeterWindow>,
    pub long_3s: Option<W5MeterWindow>,
    pub(crate) short_seal: Option<PcmWindowSeal>,
    pub(crate) long_seal: Option<PcmWindowSeal>,
}

pub(crate) type W5MeasuredPoint = (crate::meter_session::TimeRawPoint, W5MeterWindows);

#[derive(Default)]
pub(crate) struct W5MeterTail(VecDeque<W5MeasuredPoint>);

impl W5MeterTail {
    pub(crate) fn latest(&self) -> Option<&W5MeasuredPoint> {
        self.0.back()
    }

    pub(crate) fn iter(&self) -> impl Iterator<Item = &W5MeasuredPoint> {
        self.0.iter()
    }

    pub(crate) fn clear(&mut self) {
        self.0.clear();
    }

    pub(crate) fn observed(&mut self, new: Option<W5MeasuredPoint>) {
        let identity = |windows: W5MeterWindows| {
            windows
                .short_400ms
                .or(windows.long_3s)
                .map(|w| w.start.identity)
        };
        let Some(new) = new else {
            return self.clear();
        };
        if self.latest().is_some_and(|(last, windows)| {
            last.wire.span != new.0.wire.span
                || last.wire.run != new.0.wire.run
                || last.wire.observed >= new.0.wire.observed
                || identity(*windows) != identity(new.1)
        }) {
            self.clear();
        }
        if self.0.len() == crate::meter_delta_history::w5_level_reader::MAX_POINTS {
            self.0.pop_front();
        }
        self.0.push_back(new);
    }
}

pub struct W5WindowTracker {
    pending: VecDeque<Span>,
    queued: u64,
    continuous: Span,
    sample_rate: u32,
    channels: u32,
    short_frames: u64,
    long_frames: u64,
    pcm: CellSeals,
    last_pcm: Option<W5ActiveSpan>,
}

impl W5WindowTracker {
    pub fn new(sample_rate: u32, channels: u32) -> Self {
        // Match the rounded 100-ms units used by MeterSession/ebur128 and TP.
        let cell = (u64::from(sample_rate) + 5) / 10;
        Self {
            pending: VecDeque::with_capacity(MAX_PENDING_SPANS),
            queued: 0,
            continuous: Span::EMPTY,
            sample_rate,
            channels,
            short_frames: 4 * cell,
            long_frames: 30 * cell,
            pcm: CellSeals::default(),
            last_pcm: None,
        }
    }

    /// Only call after the MeterSession validates the active sample slice. No Record prefix.
    /// An unproved slice still has to enter the ledger as an unknown frame count.
    pub fn accept_active(&mut self, frames: u64, proof: Option<W5ActiveSpan>) {
        if frames == 0 {
            return;
        }
        let Some(total) = self.queued.checked_add(frames) else {
            self.pending.clear();
            self.queued = u64::MAX;
            self.retire();
            return;
        };
        let proof = proof.filter(|span| {
            let id = span.identity;
            id.rate == self.sample_rate
                && id.channels == self.channels
                && (1..=2).contains(&id.channels)
                && !id.pre_owner.contains(&0)
                && id.pre_run != 0
                && id.local_ring != 0
                && id.local_capture_epoch != 0
                && id.local_run != 0
                && id.local_clock_revision != 0
                && id.local_format_generation != 0
                && (if id.selected_post.is_some() {
                    (id.pre_pdc_generation == 0) == (id.post_pdc_generation == 0)
                } else {
                    id.post_pdc_generation == 0
                })
                && id.selected_post.is_none_or(|(binding, ticket)| {
                    ticket != 0
                        && binding.binding_revision != 0
                        && binding.pre_owner == id.pre_owner
                        && binding.rate == id.rate
                        && binding.channels == id.channels
                })
                && span.advanced(frames).is_some()
        });
        self.queued = total;
        if let Some(last) = self
            .pending
            .back_mut()
            .filter(|last| last.can_extend(proof))
        {
            last.frames += frames;
        } else if self.pending.len() == MAX_PENDING_SPANS {
            self.retire();
        } else {
            self.pending.push_back(Span { frames, proof });
        }
    }

    /// Retirement loses proof, not observations. EBU may still close a partial cell from
    /// already accepted input, so keep its unknown-frame debt until it really closes.
    pub fn retire(&mut self) {
        self.pcm.clear();
        self.last_pcm = None;
        self.continuous = Span::EMPTY;
        self.pending.clear();
        if self.queued > 0 {
            self.pending.push_back(Span {
                frames: self.queued,
                proof: None,
            });
        }
    }

    /// Called only when the meter itself discards buffered PCM.
    pub fn reset(&mut self) {
        self.queued = 0;
        self.retire();
    }

    /// Consume exactly the frames the real engine closed, not the latest delivered callback.
    pub fn close(&mut self, observed_frames: u64, project_end: Option<i64>) -> W5MeterWindows {
        if observed_frames == 0 {
            return W5MeterWindows::default();
        }
        if observed_frames > self.queued {
            self.reset();
            return W5MeterWindows::default();
        }
        self.queued -= observed_frames;
        let mut left = observed_frames;
        while left > 0 {
            let Some(head) = self.pending.pop_front() else {
                self.reset();
                return W5MeterWindows::default();
            };
            let used = head.frames.min(left);
            if used < head.frames {
                self.pending.push_front(head.shortened(used));
            }
            left -= used;
            if head.proof.is_none() {
                self.continuous = Span::EMPTY;
            } else if self.continuous.can_extend(head.proof) {
                self.continuous.frames += used;
            } else {
                self.continuous = Span {
                    frames: used,
                    proof: head.proof,
                };
            }
            if self.continuous.frames > self.long_frames {
                self.continuous = self
                    .continuous
                    .shortened(self.continuous.frames - self.long_frames);
            }
        }
        let Some(end) = self
            .continuous
            .proof
            .and_then(|proof| proof.advanced(self.continuous.frames))
            .filter(|end| Some(end.project_start) == project_end)
        else {
            self.continuous = Span::EMPTY;
            return W5MeterWindows::default();
        };
        let window = |frames| {
            (frames != 0 && frames <= self.continuous.frames)
                .then(|| {
                    self.continuous
                        .shortened(self.continuous.frames - frames)
                        .proof
                })
                .flatten()
                .map(|start| W5MeterWindow {
                    start,
                    project_end: end.project_start,
                    pre_processing_end: end.pre_processing_start,
                })
        };
        W5MeterWindows {
            short_400ms: window(self.short_frames),
            long_3s: window(self.long_frames),
            ..W5MeterWindows::default()
        }
    }

    /// Only Meter worker: digest complete EBU-consumed source cells and their actually consumed
    /// adjacent raw frame. This never adds a PCM read, copy or compute to the Audio Thread.
    pub(crate) fn close_observed(&mut self, pcm: &[f64], endpoint: Option<i64>) -> W5MeterWindows {
        let channels = self.channels as usize;
        if !(1..=2).contains(&channels) {
            self.retire();
            return W5MeterWindows::default();
        }
        let frames = (pcm.len() / channels) as u64;
        let mut windows = self.close(frames, endpoint);
        let cell = (u64::from(self.sample_rate) + 5) / 10;
        let begin = (frames == cell
            && pcm.len().is_multiple_of(channels)
            && self.continuous.frames >= frames)
            .then(|| {
                self.continuous
                    .shortened(self.continuous.frames - frames)
                    .proof
            })
            .flatten()
            .filter(|proof| proof.identity.pre_pdc_generation != 0);
        let Some(begin) = begin else {
            // Watch admission can start mid-publication. Although that cell cannot
            // contribute to a window, its last frame can already be proved by the
            // same Meter ledger. Retiring it here loses the only adjacent offset
            // witness for the first complete window after that transition.
            self.last_pcm = self
                .continuous
                .proof
                .filter(|span| {
                    frames > 0
                        && pcm.len().is_multiple_of(channels)
                        && self.continuous.frames > 0
                        && span.identity.pre_pdc_generation != 0
                })
                .and_then(|span| span.advanced(self.continuous.frames))
                .filter(|end| Some(end.project_start) == endpoint);
            if self.last_pcm.is_some() {
                self.pcm.seed_adjacent(&pcm[pcm.len() - channels..]);
            } else {
                self.pcm.clear();
            }
            // A partial cell carries only the boundary witness, not a published
            // window or one of the 4/30 full digest cells.
            return if frames == cell {
                windows
            } else {
                W5MeterWindows::default()
            };
        };
        if !self.last_pcm.is_some_and(|end| end.accompanies(begin)) {
            self.pcm.clear();
        }
        self.last_pcm = begin.advanced(frames);
        self.pcm.push(pcm, channels);
        if windows.short_400ms.is_some() {
            windows.short_seal = self.pcm.seal(4);
        }
        if windows.long_3s.is_some() {
            windows.long_seal = self.pcm.seal(30);
        }
        windows
    }
}

#[cfg(test)]
#[path = "w5_meter_window_tests.rs"]
mod tests;
