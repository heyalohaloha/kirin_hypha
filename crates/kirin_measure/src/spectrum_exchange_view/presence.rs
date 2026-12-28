use super::*;

impl SpectrumCoordinator {
    pub(in crate::spectrum_exchange) fn store_absolute_view(
        &self,
        status: SpectrumViewStatus,
        timeline: crate::AbsoluteTimeline,
        observed_token: Option<(u64, u64)>,
    ) -> bool {
        let mut view = match self.view.lock() {
            Ok(view) => view,
            Err(poisoned) => poisoned.into_inner(),
        };
        if observed_token.is_some_and(|token| self.runtime.analysis_clock_token() != token) {
            return false;
        }
        *view = SpectrumViewSnapshot {
            status,
            analysis_mode: self.runtime.analysis_mode(),
            channel_mode: self.runtime.channel_mode(),
            channels: self.runtime.num_channels() as u8,
            difference: None,
            spectrum_timeline: Default::default(),
            post_spectrum: None,
            post_spectrum_history: Default::default(),
            perceptual_difference: None,
            perceptual_timeline: Default::default(),
            absolute_timeline: timeline,
            analysis_owner_names: Default::default(),
            analysis_occupied_slots: 0,
        };
        // The authority must travel with the frame through the same lock.
        if let Some(token) = observed_token {
            self.stamp_stateful_clock_under_view_lock(token);
        }
        true
    }

    pub(in crate::spectrum_exchange) fn store_analysis_in_use(
        &self,
        analysis_owner_names: [String; crate::ANALYSIS_SLOT_COUNT],
        analysis_occupied_slots: u8,
    ) {
        if self.runtime.analysis_mode() == crate::AnalysisViewMode::Attack {
            self.store_attack_view(crate::AttackPairViewSnapshot {
                status: SpectrumViewStatus::InUse,
                ..Default::default()
            });
        }
        if self.runtime.mid_side_enabled() {
            self.store_mid_side_in_use(analysis_owner_names.clone());
        }
        let mut view = match self.view.lock() {
            Ok(view) => view,
            Err(poisoned) => poisoned.into_inner(),
        };
        *view = SpectrumViewSnapshot {
            status: SpectrumViewStatus::InUse,
            analysis_mode: self.runtime.analysis_mode(),
            channel_mode: self.runtime.channel_mode(),
            channels: self.runtime.num_channels() as u8,
            difference: None,
            spectrum_timeline: Default::default(),
            post_spectrum: None,
            post_spectrum_history: Default::default(),
            perceptual_difference: None,
            perceptual_timeline: Default::default(),
            absolute_timeline: Default::default(),
            analysis_owner_names,
            analysis_occupied_slots,
        };
    }
}
