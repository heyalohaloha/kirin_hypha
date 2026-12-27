//! Worker-only invalidation after a non-finite input frame, and the checks that decide
//! whether an analysed frame is still the current one. No RT writes.
use super::assemblers::AbsoluteAssembler;
use super::{AbsoluteSlot, Ordering, PerceptualHistory, SpectrumHistory, SpectrumRuntime};
use crate::absolute_timeline::AbsoluteFrame;
use crate::perceptual::PerceptualFrame;
use crate::spectrum::AnalysisViewMode;
use rtrb::Consumer;

impl SpectrumRuntime {
    pub(super) fn local_render_gap_proven(&self, generation: u64, stream_generation: u64) -> bool {
        self.selection().generation == generation
            && self.stream_generation.load(Ordering::Acquire) == stream_generation
            && super::ingress::definition_is_local_render(
                self.clock_definition.load(Ordering::Acquire),
            )
            && self.stream_generation.load(Ordering::Acquire) == stream_generation
    }

    pub(super) fn begin_absolute_pcm(
        &self,
        analyzer: &mut AbsoluteAssembler,
        start: i64,
        generation: u64,
        stream_generation: u64,
    ) -> bool {
        if analyzer.forward_gap(start, generation)
            && self.local_render_gap_proven(generation, stream_generation)
        {
            self.invalidate_pcm_gap();
        }
        analyzer.begin_block(start, generation)
    }
    pub(super) fn pcm_gap_still_current(&self, observed: u64) -> bool {
        observed.is_multiple_of(2) && self.pcm_gap_sequence.load(Ordering::Acquire) == observed
    }

    pub(super) fn invalidate_pcm_gap(&self) {
        // The single worker owns this sequence. Readers crossing the invalidation
        // cannot return a clone of a previous aperture under the same selection.
        self.pcm_gap_sequence.fetch_add(1, Ordering::AcqRel);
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
        self.pcm_gap_sequence.fetch_add(1, Ordering::Release);
    }

    pub(super) fn invalidate_pcm_gap_and_discard(
        &self,
        samples: &mut Consumer<f32>,
        remaining: usize,
    ) {
        self.invalidate_pcm_gap();
        // Assembler is reset by the caller's incomplete-block path. Consume
        // the remaining native frames of this rejected descriptor exactly once.
        for _ in 0..remaining {
            if samples.pop().is_err() {
                break;
            }
        }
    }

    pub(super) fn perceptual_frame_is_current(
        &self,
        frame: &PerceptualFrame,
        stream_generation: u64,
    ) -> bool {
        let selection = self.selection();
        let command = self.analysis_commands.for_generation(selection.generation);
        self.enabled.load(Ordering::Acquire)
            && stream_generation != 0
            && stream_generation == self.stream_generation.load(Ordering::Acquire)
            && selection.mode == AnalysisViewMode::Perceptual
            && frame.generation == selection.generation
            && command.is_some_and(|command| {
                Some(frame.state_epoch_samples) == command.perceptual_state_epoch
            })
            && frame.channel_mode == selection.channel_mode()
            && frame.channels as usize == selection.analysis_channels(self.layout)
    }

    pub(super) fn absolute_frame_is_current(
        &self,
        frame: &AbsoluteFrame,
        stream_generation: u64,
    ) -> bool {
        let selection = self.selection();
        self.enabled.load(Ordering::Acquire)
            && stream_generation != 0
            && stream_generation == self.stream_generation.load(Ordering::Acquire)
            && selection.mode == AnalysisViewMode::Absolute
            && frame.generation == selection.generation
            && frame.channels as usize == selection.analysis_channels(self.layout)
            && frame.is_valid()
    }
}
