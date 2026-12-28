//! POST spectrum receipts kept or stored under the view lock.
use super::super::PostSpectrumWindow;
use super::*;

impl SpectrumCoordinator {
    pub(in crate::spectrum_exchange) fn retain_post_spectrum_on_busy(
        &self,
        receipt: PostSpectrumWindow,
        status: SpectrumViewStatus,
    ) -> bool {
        let mut view = self.view.lock().unwrap_or_else(|p| p.into_inner());
        if !self.runtime.spectrum_history_is_current(receipt.identity)
            || !self
                .runtime
                .spectrum_clock_is_current(receipt.clock_revision)
            || self.stateful_clock_token() != self.runtime.analysis_clock_token()
            || view.analysis_mode != AnalysisViewMode::Spectrum
            || view.channel_mode != self.runtime.channel_mode()
            || view.channels != self.runtime.num_channels() as u8
            || !view.post_spectrum.as_ref().is_some_and(|frame| {
                frame.presentation_end_samples == receipt.end_samples
                    && frame.generation >= self.runtime.spectrum_scope_edge()
            })
        {
            return false;
        }
        view.status = status;
        view.difference = None;
        view.spectrum_timeline.clear();
        true
    }

    pub(in crate::spectrum_exchange) fn store_spectrum_view(
        &self,
        status: SpectrumViewStatus,
        difference: Option<SpectrumDifference>,
        post_history: Option<(&SpectrumHistory, (u64, u64))>,
    ) {
        // Cancel an old pair on current clock evidence even when LOW has no complete frame.
        let (history, token) = post_history.unzip();
        let history = history.filter(|h| difference.is_some() || h.newest().is_some());
        self.store_view_with_post_spectrum(status, difference, None, false, history, token);
    }
    pub(in crate::spectrum_exchange) fn store_unpaired_spectrum_view(
        &self,
        history: &SpectrumHistory,
        observed_token: (u64, u64),
    ) -> bool {
        self.store_view_with_post_spectrum(
            SpectrumViewStatus::NoPair,
            None,
            None,
            false,
            Some(history),
            Some(observed_token),
        )
    }
}
