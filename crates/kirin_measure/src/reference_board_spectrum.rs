//! One detached instance of the existing A spectrum assembler. No second worker.
use super::reference_board_receipt::{BoardConfig, BoardInterval};
use crate::spectrum::{SpectrumAnalyzer, SpectrumError, SpectrumFrame};
use crate::spectrum_runtime_assemblers::SpectrumAssembler;

pub(super) struct BoardSpectrum {
    assembler: SpectrumAssembler,
    config: BoardConfig,
    latest: Option<SpectrumFrame>,
}

impl BoardSpectrum {
    pub(super) fn new(config: BoardConfig) -> Result<Self, SpectrumError> {
        let analyzer = SpectrumAnalyzer::new_for_scope(config.sample_rate, config.spectrum_scope)?;
        Ok(Self {
            assembler: SpectrumAssembler::new(analyzer, config.layout.channel_count()),
            config,
            latest: None,
        })
    }

    pub(super) fn reset(&mut self) {
        self.assembler.reset();
        self.latest = None;
    }

    pub(super) fn push(&mut self, pcm: &[f32], interval: BoardInterval) {
        if !self
            .assembler
            .begin_block(interval.host.start, interval.identity.generation)
        {
            self.latest = None;
            return;
        }
        for frame in pcm.chunks_exact(self.config.layout.channel_count()) {
            if let Some(spectrum) = self.assembler.push_frame(
                frame[0],
                frame.get(1).copied(),
                self.config.spectrum_mode,
            ) {
                self.latest = Some(spectrum);
            }
        }
    }

    pub(super) fn latest(&self) -> Option<&SpectrumFrame> {
        self.latest.as_ref()
    }

    pub(super) fn has_full_aperture(&self) -> bool {
        !self.assembler.window_is_short()
    }
}
