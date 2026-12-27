use std::collections::VecDeque;
use std::sync::atomic::Ordering;
use std::sync::Mutex;
use std::time::Instant;

#[path = "spectrum_runtime_watch.rs"]
mod watch;
pub(crate) use watch::{WatchSpectrumFrames, WatchSpectrumProof};

use super::{SpectrumRuntime, NO_PRESENTATION_POSITION};
use crate::perceptual::PerceptualFrame;
use crate::spectrum::{AnalysisViewMode, SpectrumChannelMode};

#[path = "spectrum_runtime_spectrum_history.rs"]
mod spectrum_history;
pub(crate) use spectrum_history::SpectrumLapOrigin;
pub use spectrum_history::{SpectrumHistory, SPECTRUM_HISTORY_CAPACITY};
pub const PERCEPTUAL_HISTORY_CAPACITY: usize = 16;

#[derive(Clone, Debug)]
pub(super) struct StampedSnapshot<T> {
    pub(super) value: T,
    pub(super) identity: SnapshotIdentity,
    // Only the already-running Spectrum worker sets this, alongside its published value.
    pub(super) spectrum_written_at: Option<Instant>,
}

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub(crate) struct SnapshotIdentity {
    pub(super) stream_generation: u64,
    pub(super) selection: u64,
    pub(super) clock_definition: u64,
}

pub(crate) enum SpectrumHistoryRead {
    Ready {
        history: SpectrumHistory,
        clock: Option<super::SpectrumClockKind>,
        identity: SnapshotIdentity,
        written_at: Option<Instant>,
    },
    Busy(SnapshotIdentity),
    Unavailable,
}

#[path = "spectrum_runtime_absolute_delivery.rs"]
mod absolute_delivery;
pub(super) use absolute_delivery::AbsoluteSlot;

impl<T> StampedSnapshot<T> {
    pub(super) fn new(value: T) -> Self {
        Self {
            value,
            identity: SnapshotIdentity::default(),
            spectrum_written_at: None,
        }
    }

    pub(super) fn clear_to(&mut self, value: T) {
        self.value = value;
        self.identity = SnapshotIdentity::default();
        self.spectrum_written_at = None;
    }
}

#[derive(Clone, Debug, Default)]
pub struct PerceptualHistory {
    frames: VecDeque<PerceptualFrame>,
}

impl PerceptualHistory {
    pub(crate) fn with_capacity() -> Self {
        Self {
            frames: VecDeque::with_capacity(PERCEPTUAL_HISTORY_CAPACITY),
        }
    }

    pub(crate) fn push(&mut self, frame: PerceptualFrame) {
        if self.frames.len() == PERCEPTUAL_HISTORY_CAPACITY {
            self.frames.pop_front();
        }
        self.frames.push_back(frame);
    }

    pub fn newest(&self) -> Option<&PerceptualFrame> {
        self.frames.back()
    }

    pub fn matching_presentation_end(
        &self,
        presentation_end_samples: i64,
    ) -> Option<&PerceptualFrame> {
        self.frames
            .iter()
            .rev()
            .find(|frame| frame.presentation_end_samples == presentation_end_samples)
    }

    pub fn frames(&self) -> impl DoubleEndedIterator<Item = &PerceptualFrame> + ExactSizeIterator {
        self.frames.iter()
    }
}

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub struct SpectrumRuntimeStats {
    pub enabled: bool,
    pub worker_running: bool,
    pub analysis_mode: AnalysisViewMode,
    pub channel_mode: SpectrumChannelMode,
    pub channels: u8,
    pub pushed_blocks: u64,
    pub dropped_blocks: u64,
    pub analyzed_frames: u64,
    pub analyzed_perceptual_frames: u64,
    pub analyzed_absolute_frames: u64,
    pub analyzed_mid_side_frames: u64,
}

#[path = "spectrum_runtime_exchange_read.rs"]
mod exchange_read;

impl SpectrumRuntime {
    fn try_current_snapshot<T: Clone>(
        &self,
        slot: &Mutex<StampedSnapshot<T>>,
        empty: impl FnOnce(&T) -> bool,
        after_clone: impl FnOnce(),
    ) -> Option<T> {
        let gap = self.pcm_gap_sequence.load(Ordering::Acquire);
        let before = self.current_snapshot_identity();
        let snapshot = slot.try_lock().ok()?.clone();
        after_clone();
        let after = self.current_snapshot_identity();
        (self.pcm_gap_still_current(gap)
            && before.stream_generation != 0
            && before == after
            && (empty(&snapshot.value) || before == snapshot.identity))
            .then_some(snapshot.value)
    }

    pub(super) fn current_snapshot_identity(&self) -> SnapshotIdentity {
        SnapshotIdentity {
            stream_generation: self.stream_generation.load(Ordering::Acquire),
            selection: self.selection.load(Ordering::Acquire),
            clock_definition: self.clock_definition.load(Ordering::Acquire),
        }
    }

    pub fn try_history(&self) -> Option<SpectrumHistory> {
        self.try_current_snapshot(&self.history, |history| history.newest().is_none(), || {})
    }

    /// Clone and alignment authority belong to the same producer identity.
    pub fn try_history_with_alignment(&self) -> Option<(SpectrumHistory, bool)> {
        let gap = self.pcm_gap_sequence.load(Ordering::Acquire);
        let before = self.current_snapshot_identity();
        let history = self.try_history()?;
        let aligned = self.observed_clock_for_snapshot(before)
            == Some(super::SpectrumClockKind::Presentation);
        (self.pcm_gap_still_current(gap) && before == self.current_snapshot_identity())
            .then_some((history, aligned))
    }

    pub fn try_aligned_history(&self) -> Option<SpectrumHistory> {
        self.try_history_with_alignment()
            .filter(|(_, aligned)| *aligned)
            .map(|(history, _)| history)
    }

    pub fn presentation_clock_aligned(&self) -> bool {
        self.spectrum_clock_kind() == Some(super::SpectrumClockKind::Presentation)
    }

    /// History and coordinate meaning must come from the same producer identity.
    pub fn try_history_with_clock(
        &self,
    ) -> Option<(SpectrumHistory, Option<super::SpectrumClockKind>)> {
        let gap = self.pcm_gap_sequence.load(Ordering::Acquire);
        let before = self.current_snapshot_identity();
        let history = self.try_history()?;
        let clock = self.observed_clock_for_snapshot(before);
        (self.pcm_gap_still_current(gap) && before == self.current_snapshot_identity())
            .then_some((history, clock))
    }

    fn observed_clock_for_snapshot(
        &self,
        identity: SnapshotIdentity,
    ) -> Option<super::SpectrumClockKind> {
        // An empty snapshot may be current before its first input. A definition,
        // especially legacy 0, does not itself attest to an observed clock.
        let kind = self.spectrum_clock_kind()?;
        (identity == self.current_snapshot_identity()).then_some(kind)
    }

    pub fn spectrum_clock_kind(&self) -> Option<super::SpectrumClockKind> {
        // Legacy presentation uses definition 0, including at construction.
        // Do not give it meaning without a currently observed input endpoint.
        let before = self.analysis_clock_token();
        self.latest_presentation_end()?;
        let kind =
            super::ingress::definition_clock_kind(self.clock_definition.load(Ordering::Acquire));
        (before == self.analysis_clock_token())
            .then_some(kind)
            .flatten()
    }

    pub(crate) fn spectrum_clock_revision(&self) -> u64 {
        self.clock_revision.load(Ordering::Acquire)
    }

    pub(crate) fn analysis_clock_token(&self) -> (u64, u64) {
        (
            self.spectrum_clock_revision(),
            self.stream_generation.load(Ordering::Acquire),
        )
    }

    pub fn output_latency_unavailable(&self) -> bool {
        let selection = self.selection.load(Ordering::Acquire);
        super::AnalysisSelection::decode(selection, self.layout)
            .is_some_and(|selection| selection.mode == AnalysisViewMode::Perceptual)
            && self.output_latency_unavailable.load(Ordering::Acquire) == selection
            && self.selection.load(Ordering::Acquire) == selection
    }

    pub(crate) fn spectrum_clock_is_current(&self, revision: u64) -> bool {
        revision != 0
            && revision == self.spectrum_clock_revision()
            && self.stream_generation.load(Ordering::Acquire) != 0
    }

    pub fn try_perceptual_history(&self) -> Option<PerceptualHistory> {
        self.try_current_snapshot(
            &self.perceptual_history,
            |history| history.newest().is_none(),
            || {},
        )
    }

    pub fn try_perceptual_history_with_clock(
        &self,
    ) -> Option<(PerceptualHistory, super::SpectrumClockKind)> {
        let gap = self.pcm_gap_sequence.load(Ordering::Acquire);
        let before = self.current_snapshot_identity();
        let history = self.try_perceptual_history()?;
        self.observed_clock_for_snapshot(before)
            .filter(|kind| {
                matches!(
                    kind,
                    super::SpectrumClockKind::Presentation
                        | super::SpectrumClockKind::AaxEngine
                        | super::SpectrumClockKind::Vst3Content
                        | super::SpectrumClockKind::AudioUnitRender
                )
            })
            .filter(|_| self.pcm_gap_still_current(gap))
            .map(|kind| (history, kind))
    }

    pub fn try_absolute_history(&self) -> Option<crate::AbsoluteTimeline> {
        self.try_current_snapshot(&self.absolute_history, AbsoluteSlot::empty, || {})
            .map(|slot| slot.current)
    }

    pub fn try_mid_side_frame(&self) -> Option<Option<crate::MidSideSpectrumFrame>> {
        self.try_current_snapshot(&self.latest_mid_side, Option::is_none, || {})
    }

    #[cfg(test)]
    pub(super) fn try_history_after_clone_for_test(
        &self,
        after_clone: impl FnOnce(),
    ) -> Option<SpectrumHistory> {
        self.try_current_snapshot(
            &self.history,
            |history| history.newest().is_none(),
            after_clone,
        )
    }

    #[cfg(test)]
    pub(super) fn try_perceptual_history_after_clone_for_test(
        &self,
        after_clone: impl FnOnce(),
    ) -> Option<PerceptualHistory> {
        self.try_current_snapshot(
            &self.perceptual_history,
            |history| history.newest().is_none(),
            after_clone,
        )
    }

    #[cfg(test)]
    pub(super) fn try_absolute_history_after_clone_for_test(
        &self,
        after_clone: impl FnOnce(),
    ) -> Option<crate::AbsoluteTimeline> {
        self.try_current_snapshot(&self.absolute_history, AbsoluteSlot::empty, after_clone)
            .map(|slot| slot.current)
    }

    #[cfg(test)]
    pub(super) fn try_mid_side_after_clone_for_test(
        &self,
        after_clone: impl FnOnce(),
    ) -> Option<Option<crate::MidSideSpectrumFrame>> {
        self.try_current_snapshot(&self.latest_mid_side, Option::is_none, after_clone)
    }

    pub fn stats(&self) -> SpectrumRuntimeStats {
        SpectrumRuntimeStats {
            enabled: self.enabled.load(Ordering::Acquire),
            worker_running: self.worker_running.load(Ordering::Acquire),
            analysis_mode: self.analysis_mode(),
            channel_mode: self.channel_mode(),
            channels: self.num_channels as u8,
            pushed_blocks: self.pushed_blocks.load(Ordering::Relaxed),
            dropped_blocks: self.dropped_blocks.load(Ordering::Relaxed),
            analyzed_frames: self.analyzed_frames.load(Ordering::Relaxed),
            analyzed_perceptual_frames: self.analyzed_perceptual_frames.load(Ordering::Relaxed),
            analyzed_absolute_frames: self.analyzed_absolute_frames.load(Ordering::Relaxed),
            analyzed_mid_side_frames: self.analyzed_mid_side_frames.load(Ordering::Relaxed),
        }
    }

    /// Fixture receipt only; does not change ingress, clocks, worker scheduling or results.
    /// # Safety
    /// Call on the sole producer thread between callbacks, without another producer or
    /// concurrent destruction. `slots()` updates the producer's thread-local cached head.
    #[cfg(any(test, feature = "test-support"))]
    pub unsafe fn input_drained_for_test(&self) -> bool {
        let samples = unsafe { &*self.sample_producer.get() };
        let blocks = unsafe { &*self.block_producer.get() };
        samples.slots() == samples.buffer().capacity()
            && blocks.slots() == blocks.buffer().capacity()
    }

    pub fn latest_presentation_end(&self) -> Option<i64> {
        let value = self.latest_presentation_end.load(Ordering::Acquire);
        (value != NO_PRESENTATION_POSITION).then_some(value)
    }

    pub fn perceptual_state_epoch(&self) -> Option<i64> {
        let value = self
            .requested_perceptual_state_epoch
            .load(Ordering::Acquire);
        (value != NO_PRESENTATION_POSITION).then_some(value)
    }

    pub fn applied_selection_generation(&self) -> Option<u64> {
        let encoded = self.applied_selection.load(Ordering::Acquire);
        super::AnalysisSelection::decode(encoded, self.layout).map(|selection| selection.generation)
    }

    /// Control/worker thread only. `None` arms ingress without allowing stateful analysis.
    pub fn set_perceptual_state_epoch(&self, epoch: Option<i64>) -> bool {
        let encoded = epoch.unwrap_or(NO_PRESENTATION_POSITION);
        if epoch.is_some_and(|value| {
            let aperture = i64::from(self.sample_rate / crate::PERCEPTUAL_PRESENTATION_HZ);
            aperture <= 0 || value.rem_euclid(aperture) != 0
        }) {
            return false;
        }
        let previous = self
            .requested_perceptual_state_epoch
            .load(Ordering::Acquire);
        if previous != encoded {
            if epoch.is_some() && self.analysis_mode() != AnalysisViewMode::Perceptual {
                return false;
            }
            if self.update_perceptual_epoch(epoch) != Some(true) {
                return false;
            }
            self.perceptual_rearm_required
                .store(false, Ordering::Release);
            if let Ok(mut history) = self.perceptual_history.lock() {
                history.clear_to(PerceptualHistory::with_capacity());
            }
            if let Ok(mut history) = self.absolute_history.lock() {
                history.clear_to(AbsoluteSlot::default());
            }
            self.wake.1.notify_all();
        }
        true
    }

    pub(crate) fn perceptual_rearm_pending(&self) -> bool {
        self.perceptual_rearm_required.load(Ordering::Acquire)
    }

    pub fn take_perceptual_rearm_required(&self) -> bool {
        self.perceptual_rearm_required.swap(false, Ordering::AcqRel)
    }

    /// Control/worker thread only. Spectrum, Perceptual, and Absolute analysis are exclusive.
    pub fn set_analysis_mode(&self, mode: AnalysisViewMode) -> bool {
        let Some(changed) = self.update_selection(|current| {
            Some(super::AnalysisSelection {
                mode,
                mid_side: current.mid_side && mode == AnalysisViewMode::Spectrum,
                ..current
            })
        }) else {
            return false;
        };
        if changed {
            self.perceptual_rearm_required
                .store(false, Ordering::Release);
            if let Ok(mut history) = self.history.lock() {
                history.clear_to(SpectrumHistory::with_capacity());
            }
            if let Ok(mut history) = self.perceptual_history.lock() {
                history.clear_to(PerceptualHistory::with_capacity());
            }
            if let Ok(mut history) = self.absolute_history.lock() {
                history.clear_to(AbsoluteSlot::default());
            }
            self.clear_mid_side_frame();
            self.wake.1.notify_all();
        }
        true
    }
}
