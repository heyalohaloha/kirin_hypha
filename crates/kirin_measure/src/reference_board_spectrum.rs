//! One detached instance of the existing A spectrum assembler. No second worker.
use super::reference_board_receipt::{BoardConfig, BoardInterval};
use crate::spectrum::{SpectrumAnalyzer, SpectrumError, SpectrumFrame, SPECTRUM_PRESENTATION_HZ};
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

    pub(super) fn latest_at(&self, observed_end: i64) -> Option<&SpectrumFrame> {
        let frame = self.latest.as_ref()?;
        let age = observed_end.checked_sub(frame.presentation_end_samples)?;
        let cadence = i64::from(self.config.sample_rate / SPECTRUM_PRESENTATION_HZ);
        // A prior FFT is useful between due points only. A failed analysis at
        // the next scheduled position must not attach old FREQ to a new receipt.
        (cadence > 0 && (0..cadence).contains(&age)).then_some(frame)
    }

    pub(super) fn has_full_aperture(&self) -> bool {
        !self.assembler.window_is_short()
    }
}
