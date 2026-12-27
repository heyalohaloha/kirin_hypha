//! Current ordinary LOW analysis segment on the non-RT spectrum worker.
use super::{assemblers::SpectrumAssembler, SpectrumHistory, SpectrumRuntime, StampedSnapshot};
use crate::pass_facts::HeardAt;
use crate::spectrum::{SpectrumFrame, SpectrumScope};
use std::sync::atomic::Ordering;

impl SpectrumRuntime {
    pub(super) fn begin_spectrum_ingress(
        &self,
        assembler: &mut SpectrumAssembler,
        start: i64,
        generation: u64,
        stream_generation: u64,
        scope: SpectrumScope,
    ) -> bool {
        if assembler.forward_gap(start, generation)
            && self.local_render_gap_proven(generation, stream_generation)
        {
            self.invalidate_pcm_gap();
        }
        let began = assembler.begin_block(start, generation);
        self.publish_live_transport(assembler);
        self.observe_low_segment(assembler, scope);
        began
    }

    /// Whatever is still queued, this block included, arrived before now.
    pub(super) fn note_heard(
        &self,
        assembler: &mut SpectrumAssembler,
        block: &super::SpectrumIngressBlock,
        queued_samples: impl Fn() -> usize,
    ) {
        let waiting = || u64::try_from(queued_samples() / self.num_channels.max(1)).ok();
        assembler.note_heard(
            block.presentation_start_samples,
            HeardAt::behind(waiting, self.sample_rate),
        );
    }

    pub(super) fn finish_spectrum_ingress(
        &self,
        assembler: &SpectrumAssembler,
        scope: SpectrumScope,
    ) {
        self.publish_live_transport(assembler);
        // A malformed or incomplete block can reset the assembler during consumption.
        self.observe_low_segment(assembler, scope);
        self.spectrum_window_short
            .store(assembler.window_is_short(), Ordering::Release);
    }

    fn publish_live_transport(&self, assembler: &SpectrumAssembler) {
        self.spectrum_lap_origin_epoch
            .store(assembler.lap_origin_epoch(), Ordering::Release);
        self.spectrum_transport_lap
            .store(assembler.transport_lap(), Ordering::Release);
    }

    fn observe_low_segment(&self, assembler: &SpectrumAssembler, scope: SpectrumScope) {
        if scope != SpectrumScope::Low
            || self.low_segment.load(Ordering::Relaxed) == assembler.segment()
        {
            return;
        }
        // Invalidate cached readers before accepting a new series. A LOW window
        // can be full but still waiting for its first FFT cadence.
        self.low_history_continuity.store(0, Ordering::Release);
        self.low_segment
            .store(assembler.segment(), Ordering::Relaxed);
        if let Ok(mut history) = self.history.lock() {
            history.clear_to(SpectrumHistory::with_capacity());
        }
    }

    pub(super) fn publish_spectrum(
        &self,
        frame: SpectrumFrame,
        stream_generation: u64,
        selection: u64,
        assembler: &SpectrumAssembler,
    ) {
        if !self.frame_is_current(&frame, stream_generation) {
            return;
        }
        self.analyzed_frames.fetch_add(1, Ordering::Relaxed);
        if let Ok(mut history) = self.history.lock() {
            if self.frame_is_current(&frame, stream_generation) {
                let lap = assembler.lap_origin();
                let identity = super::state::SnapshotIdentity {
                    stream_generation,
                    selection,
                    clock_definition: self.clock_definition.load(Ordering::Acquire),
                };
                if history.identity != identity || history.value.lap_origin() != Some(lap) {
                    history.value = SpectrumHistory::with_capacity();
                }
                let scope = frame.scope;
                let heard = assembler.heard_ns(frame.presentation_end_samples);
                let published = history.value.push(frame);
                // The source saw the wrap even if neither side emitted a
                // frame before the exact same endpoint was reached again.
                history.value.set_lap_origin(lap);
                history.value.set_heard_ns(heard);
                history
                    .value
                    .stamp_local_origin(assembler.lap_origin_epoch());
                history.value.local_cycle = assembler.cycle;
                history.identity = identity;
                self.mark_spectrum_publication(&mut history, published, scope);
            }
        }
    }

    fn mark_spectrum_publication(
        &self,
        history: &mut StampedSnapshot<SpectrumHistory>,
        published: bool,
        scope: SpectrumScope,
    ) {
        history.spectrum_written_at = published.then(std::time::Instant::now);
        history
            .value
            .stamp_local_publication(history.spectrum_written_at);
        if published && scope == SpectrumScope::Low {
            self.low_history_continuity
                .store(history.value.continuity(), Ordering::Release);
        }
    }

    pub(crate) fn spectrum_transport_lap(&self) -> u64 {
        self.spectrum_transport_lap.load(Ordering::Acquire)
    }

    pub(crate) fn lap_origin_epoch_is_current(&self, observed: u64) -> bool {
        observed != 0 && self.spectrum_lap_origin_epoch.load(Ordering::Acquire) == observed
    }

    pub(crate) fn low_history_is_current(&self, history: &SpectrumHistory) -> bool {
        self.spectrum_scope() != SpectrumScope::Low
            || (history.continuity() != 0
                && history.continuity() == self.low_history_continuity.load(Ordering::Acquire))
    }
}
