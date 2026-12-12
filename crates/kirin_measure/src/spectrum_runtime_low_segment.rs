//! Current ordinary LOW analysis segment on the non-RT spectrum worker.
use super::{
    assemblers::SpectrumAssembler, state::SpectrumLapOrigin, SpectrumHistory, SpectrumRuntime,
    StampedSnapshot,
};
use crate::spectrum::{SpectrumFrame, SpectrumScope};
use std::sync::atomic::Ordering;

impl SpectrumRuntime {
    pub(super) fn begin_spectrum_ingress(
        &self,
        assembler: &mut SpectrumAssembler,
        start: i64,
        generation: u64,
        scope: SpectrumScope,
    ) -> bool {
        let began = assembler.begin_block(start, generation);
        self.spectrum_transport_lap
            .store(assembler.transport_lap(), Ordering::Release);
        self.observe_low_segment(assembler, scope);
        began
    }

    pub(super) fn finish_spectrum_ingress(
        &self,
        assembler: &SpectrumAssembler,
        scope: SpectrumScope,
    ) {
        self.spectrum_transport_lap
            .store(assembler.transport_lap(), Ordering::Release);
        // A malformed or incomplete block can reset the assembler during consumption.
        self.observe_low_segment(assembler, scope);
        self.spectrum_window_short
            .store(assembler.window_is_short(), Ordering::Release);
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
        lap: SpectrumLapOrigin,
    ) {
        if !self.frame_is_current(&frame, stream_generation) {
            return;
        }
        self.analyzed_frames.fetch_add(1, Ordering::Relaxed);
        if let Ok(mut history) = self.history.lock() {
            if self.frame_is_current(&frame, stream_generation) {
                let identity = super::state::SnapshotIdentity {
                    stream_generation,
                    selection,
                    clock_definition: self.clock_definition.load(Ordering::Acquire),
                };
                if history.identity != identity || history.value.lap_origin() != Some(lap) {
                    history.value = SpectrumHistory::with_capacity();
                }
                let scope = frame.scope;
                let published = history.value.push(frame);
                // The source saw the wrap even if neither side emitted a
                // frame before the exact same endpoint was reached again.
                history.value.set_lap_origin(lap);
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
        if published && scope == SpectrumScope::Low {
            self.low_history_continuity
                .store(history.value.continuity(), Ordering::Release);
        }
    }

    pub(crate) fn spectrum_transport_lap(&self) -> u64 {
        self.spectrum_transport_lap.load(Ordering::Acquire)
    }

    pub(crate) fn low_history_is_current(&self, history: &SpectrumHistory) -> bool {
        self.spectrum_scope() != SpectrumScope::Low
            || (history.continuity() != 0
                && history.continuity() == self.low_history_continuity.load(Ordering::Acquire))
    }
}
