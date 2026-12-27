use super::{SpectrumCoordinator, SpectrumViewSnapshot, SpectrumViewStatus};
use crate::perceptual::PerceptualDifference;
use crate::perceptual_difference_timeline::PerceptualDifferenceTimeline;
use crate::spectrum::{AnalysisViewMode, SpectrumDifference};
use crate::spectrum_runtime::SpectrumHistory;
use std::sync::{atomic::Ordering, TryLockError};

#[path = "spectrum_exchange_view/post_store.rs"]
mod post_store;
#[path = "spectrum_exchange_view/presence.rs"]
mod presence;

impl SpectrumCoordinator {
    #[cfg(test)]
    pub(super) fn store_spectrum_sequence(
        &self,
        differences: &[SpectrumDifference],
        post_history: Option<&SpectrumHistory>,
        reset: bool,
    ) {
        self.store_stamped_spectrum_sequence(
            differences,
            post_history,
            reset,
            self.runtime.analysis_clock_token(),
        );
    }

    #[cfg(test)]
    pub(super) fn store_stamped_spectrum_sequence(
        &self,
        differences: &[SpectrumDifference],
        post_history: Option<&SpectrumHistory>,
        reset: bool,
        stateful_token: (u64, u64),
    ) {
        self.store_paired_spectrum_sequence(
            differences,
            post_history,
            reset,
            (
                stateful_token,
                self.pair_authority_revision.load(Ordering::Acquire),
            ),
        );
    }

    pub(super) fn store_paired_spectrum_sequence(
        &self,
        differences: &[SpectrumDifference],
        post_history: Option<&SpectrumHistory>,
        reset: bool,
        (stateful_token, pair): ((u64, u64), u64),
    ) -> bool {
        let mut view = self.view.lock().unwrap_or_else(|p| p.into_inner());
        if pair != self.pair_authority_revision.load(Ordering::Acquire) {
            return false;
        }
        // The exact join may have cloned a completed LOW aperture just
        // before the post worker invalidated it. Use the current local
        // continuity again at the point where the difference is published.
        let incoming_low = post_history
            .and_then(SpectrumHistory::newest)
            .is_some_and(|frame| frame.scope == crate::spectrum::SpectrumScope::Low);
        let low_is_current = || {
            let live_low = self.runtime.spectrum_scope() == crate::spectrum::SpectrumScope::Low;
            if !live_low && !incoming_low {
                return true;
            }
            live_low
                && incoming_low
                && self.runtime.analysis_clock_token() == stateful_token
                && post_history.is_some_and(|history| self.runtime.low_history_is_current(history))
        };
        if !low_is_current() {
            return false;
        }
        let continuing = !reset
            && view.status == SpectrumViewStatus::Active
            && view.analysis_mode == AnalysisViewMode::Spectrum
            && self.stateful_clock_token() == stateful_token
            && self.published_pair() == pair;
        let mut timeline = if continuing {
            std::mem::take(&mut view.spectrum_timeline)
        } else {
            Default::default()
        };
        let mut newest = if continuing {
            view.difference.take()
        } else {
            None
        };
        for difference in differences {
            if matches!(
                timeline.push(difference),
                crate::SpectrumTimelinePushResult::Appended
                    | crate::SpectrumTimelinePushResult::DefinitionReset
            ) {
                newest = Some(difference.clone());
            }
        }
        let post_spectrum_history = post_history.cloned().unwrap_or_default();
        if !low_is_current() {
            // Nothing cloned for this comparison can be displayed after the
            // LOW window was invalidated while preparing the snapshot.
            view.status = self.spectrum_gap_status();
            view.difference = None;
            view.spectrum_timeline.clear();
            view.post_spectrum = None;
            view.post_spectrum_history = Default::default();
            return false;
        }
        *view = SpectrumViewSnapshot {
            status: SpectrumViewStatus::Active,
            analysis_mode: AnalysisViewMode::Spectrum,
            channel_mode: self.runtime.channel_mode(),
            channels: self.runtime.num_channels() as u8,
            difference: newest,
            spectrum_timeline: timeline,
            post_spectrum: post_spectrum_history.newest().cloned(),
            post_spectrum_history,
            perceptual_difference: None,
            perceptual_timeline: Default::default(),
            absolute_timeline: Default::default(),
            analysis_owner_names: Default::default(),
            analysis_occupied_slots: 0,
        };
        self.stamp_stateful_clock_under_view_lock(stateful_token);
        self.post_stateful_publication[2].store(pair, Ordering::Release);
        true
    }

    fn retire_changed_publication(
        &self,
        view: &mut SpectrumViewSnapshot,
        (published, pair): ((u64, u64), u64),
    ) -> bool {
        let changed_pair = matches!(
            view.analysis_mode,
            AnalysisViewMode::Spectrum | AnalysisViewMode::Perceptual
        ) && pair != self.pair_authority_revision.load(Ordering::Acquire);
        let changed_clock = published != self.runtime.analysis_clock_token();
        if view.status != SpectrumViewStatus::Active
            || !matches!(
                view.analysis_mode,
                AnalysisViewMode::Perceptual
                    | AnalysisViewMode::Absolute
                    | AnalysisViewMode::Spectrum
            )
            || (!changed_pair && !changed_clock)
        {
            return false;
        }
        view.status = SpectrumViewStatus::WarmingUp;
        view.difference = None;
        view.spectrum_timeline.clear();
        view.perceptual_difference = None;
        view.perceptual_timeline.clear();
        view.absolute_timeline = Default::default();
        // Pair identity retires Delta, not the independent local POST trace.
        if changed_clock {
            view.post_spectrum = None;
            view.post_spectrum_history = Default::default();
        }
        true
    }

    pub fn try_view(&self) -> Option<SpectrumViewSnapshot> {
        self.try_view_after_clone(|| {})
    }

    pub(crate) fn try_view_after_clone(
        &self,
        after_clone: impl FnOnce(),
    ) -> Option<SpectrumViewSnapshot> {
        let mut stored = match self.view.try_lock() {
            Ok(view) => view,
            Err(TryLockError::WouldBlock) => return None,
            Err(TryLockError::Poisoned(poisoned)) => poisoned.into_inner(),
        };
        let revision = self.post_spectrum_clock_revision.load(Ordering::Acquire);
        let stateful_token = self.stateful_clock_token();
        let publication = (stateful_token, self.published_pair());
        self.retire_changed_publication(&mut stored, publication);
        let mut view = stored.clone();
        drop(stored);
        after_clone();
        if self.retire_changed_publication(&mut view, publication) {
            if let Ok(mut stored) = self.view.try_lock() {
                if (self.stateful_clock_token(), self.published_pair()) == publication {
                    self.retire_changed_publication(&mut stored, publication);
                }
            }
        }
        let retired_low = self.runtime.spectrum_scope() == crate::spectrum::SpectrumScope::Low
            && !self
                .runtime
                .low_history_is_current(&view.post_spectrum_history);
        if view.analysis_mode == AnalysisViewMode::Spectrum
            && view.post_spectrum.is_some()
            && (stateful_token != self.runtime.analysis_clock_token()
                || retired_low
                || view.post_spectrum.as_ref().is_some_and(|frame| {
                    if frame.scope != crate::spectrum::SpectrumScope::Full {
                        return false;
                    }
                    let history = &view.post_spectrum_history;
                    let live_lap = self.runtime.spectrum_transport_lap();
                    history.local_written_at().is_none_or(|at| {
                        self.clock_now().saturating_duration_since(at) >= super::PRESENTATION_HOLD
                    }) || history
                        .local_origin_epoch()
                        .is_some_and(|epoch| !self.runtime.lap_origin_epoch_is_current(epoch))
                        || (live_lap != 0
                            && history.transport_lap().is_none_or(|lap| {
                                lap != live_lap && lap.checked_add(1) != Some(live_lap)
                            }))
                }))
        {
            if view.status == SpectrumViewStatus::NoPair {
                view.status = SpectrumViewStatus::WarmingUp;
            }
            view.post_spectrum = None;
            view.post_spectrum_history = Default::default();
        }
        if view.analysis_mode == crate::AnalysisViewMode::Spectrum
            && view.difference.is_some()
            && (retired_low
                || self.runtime.spectrum_clock_kind().is_none()
                || (revision != 0 && !self.runtime.spectrum_clock_is_current(revision)))
        {
            view.status = if retired_low {
                self.spectrum_gap_status()
            } else {
                SpectrumViewStatus::Unavailable
            };
            view.difference = None;
            view.spectrum_timeline = Default::default();
        }
        if self.runtime.is_enabled()
            && view.analysis_mode == AnalysisViewMode::Perceptual
            && self.runtime.output_latency_unavailable()
        {
            view.status = SpectrumViewStatus::OutputLatencyUnavailable;
            view.perceptual_difference = None;
            view.perceptual_timeline = Default::default();
            view.absolute_timeline = Default::default();
        }
        if let Some((at, waiting)) = view.absolute_timeline.handoff {
            if self.clock_now().saturating_duration_since(at) >= crate::absolute_timeline::RUN_GRACE
            {
                view.status = SpectrumViewStatus::WarmingUp;
                view.absolute_timeline.clear();
                view.absolute_timeline.run_id = waiting;
            }
        }
        Some(view)
    }

    pub(super) fn stateful_clock_token(&self) -> (u64, u64) {
        (
            self.post_stateful_publication[0].load(Ordering::Acquire),
            self.post_stateful_publication[1].load(Ordering::Acquire),
        )
    }

    fn published_pair(&self) -> u64 {
        self.post_stateful_publication[2].load(Ordering::Acquire)
    }

    fn stamp_stateful_clock_under_view_lock(&self, token: (u64, u64)) {
        self.post_stateful_publication[0].store(token.0, Ordering::Release);
        self.post_stateful_publication[1].store(token.1, Ordering::Release);
    }

    pub(in crate::spectrum_exchange) fn reset_spectrum_clock_view(
        &self,
        revision: u64,
        status: SpectrumViewStatus,
    ) {
        let mut view = match self.view.lock() {
            Ok(view) => view,
            Err(poisoned) => poisoned.into_inner(),
        };
        *view = SpectrumViewSnapshot {
            status,
            analysis_mode: AnalysisViewMode::Spectrum,
            channel_mode: self.runtime.channel_mode(),
            channels: self.runtime.num_channels() as u8,
            ..Default::default()
        };
        // Stamp and view change under the same publication lock. A cloned old view can never
        // borrow the new producer's revision while a concurrent IO tick publishes new facts.
        self.post_spectrum_clock_revision
            .store(revision, Ordering::Release);
    }

    pub fn try_analysis_slot_owners(&self) -> Option<([String; crate::ANALYSIS_SLOT_COUNT], u8)> {
        let view = match self.view.try_lock() {
            Ok(view) => view,
            Err(TryLockError::WouldBlock) => return None,
            Err(TryLockError::Poisoned(poisoned)) => poisoned.into_inner(),
        };
        Some((
            view.analysis_owner_names.clone(),
            view.analysis_occupied_slots,
        ))
    }

    pub(super) fn store_view(
        &self,
        status: SpectrumViewStatus,
        difference: Option<SpectrumDifference>,
        perceptual_difference: Option<PerceptualDifference>,
    ) {
        if self.runtime.mid_side_enabled() {
            self.store_mid_side_view(status, None);
        }
        self.store_view_with_spectrum_boundary(status, difference, perceptual_difference, false);
    }

    fn store_view_with_spectrum_boundary(
        &self,
        status: SpectrumViewStatus,
        difference: Option<SpectrumDifference>,
        perceptual_difference: Option<PerceptualDifference>,
        reset_spectrum_timeline: bool,
    ) {
        self.store_view_with_post_spectrum(
            status,
            difference,
            perceptual_difference,
            reset_spectrum_timeline,
            None,
            None,
        );
    }

    fn store_view_with_post_spectrum(
        &self,
        status: SpectrumViewStatus,
        difference: Option<SpectrumDifference>,
        perceptual_difference: Option<PerceptualDifference>,
        reset_spectrum_timeline: bool,
        post_history: Option<&SpectrumHistory>,
        observed_token: Option<(u64, u64)>,
    ) -> bool {
        let mut view = match self.view.lock() {
            Ok(view) => view,
            Err(poisoned) => poisoned.into_inner(),
        };
        if observed_token.is_some_and(|token| {
            self.runtime.analysis_clock_token() != token
                || post_history.is_some_and(|history| {
                    !self.runtime.low_history_is_current(history)
                        || history
                            .local_origin_epoch()
                            .is_some_and(|epoch| !self.runtime.lap_origin_epoch_is_current(epoch))
                })
        }) {
            return false;
        }
        let continuing_spectrum = !reset_spectrum_timeline
            && status == SpectrumViewStatus::Active
            && view.status == SpectrumViewStatus::Active
            && view.analysis_mode == crate::AnalysisViewMode::Spectrum;
        let previous_difference = if continuing_spectrum {
            view.difference.take()
        } else {
            None
        };
        let mut spectrum_timeline = if continuing_spectrum {
            std::mem::take(&mut view.spectrum_timeline)
        } else {
            Default::default()
        };
        let mut published_difference = difference;
        if let Some(frame) = published_difference.as_ref() {
            let result = spectrum_timeline.push(frame);
            if matches!(
                result,
                crate::SpectrumTimelinePushResult::DuplicateIgnored
                    | crate::SpectrumTimelinePushResult::StaleIgnored
            ) {
                // A presentation endpoint is immutable. Repeated or stale worker results must
                // never replace the exact fact that the UI has already observed.
                published_difference = previous_difference;
            }
        } else {
            spectrum_timeline.clear();
        }
        // Checked inside the view lock: the scope edge changes the runtime and then clears this
        // view, so a history cloned before that edge cannot come back after the clear.
        let edge = self.runtime.spectrum_scope_edge();
        let post_spectrum_history = post_history
            .filter(|history| {
                history
                    .newest()
                    .is_none_or(|frame| frame.generation >= edge)
            })
            .cloned()
            .unwrap_or_default();
        let post_spectrum = post_spectrum_history.newest().cloned();
        *view = SpectrumViewSnapshot {
            status,
            analysis_mode: self.runtime.analysis_mode(),
            channel_mode: self.runtime.channel_mode(),
            channels: self.runtime.num_channels() as u8,
            difference: published_difference,
            spectrum_timeline,
            post_spectrum,
            post_spectrum_history,
            perceptual_difference,
            perceptual_timeline: PerceptualDifferenceTimeline::default(),
            absolute_timeline: Default::default(),
            analysis_owner_names: Default::default(),
            analysis_occupied_slots: 0,
        };
        if let Some(token) = observed_token {
            self.stamp_stateful_clock_under_view_lock(token);
        }
        true
    }

    pub(super) fn store_perceptual_view(
        &self,
        status: SpectrumViewStatus,
        differences: &[PerceptualDifference],
        observed_token: (u64, u64),
    ) -> bool {
        self.store_paired_perceptual_view(
            status,
            differences,
            (
                observed_token,
                self.pair_authority_revision.load(Ordering::Acquire),
            ),
        )
    }

    pub(super) fn store_paired_perceptual_view(
        &self,
        status: SpectrumViewStatus,
        differences: &[PerceptualDifference],
        (observed_token, pair): ((u64, u64), u64),
    ) -> bool {
        let mut view = match self.view.lock() {
            Ok(view) => view,
            Err(poisoned) => poisoned.into_inner(),
        };
        if pair != self.pair_authority_revision.load(Ordering::Acquire)
            || (status == SpectrumViewStatus::Active
                && self.runtime.analysis_clock_token() != observed_token)
        {
            return false;
        }
        let mut timeline = if status == SpectrumViewStatus::Active
            && view.status == SpectrumViewStatus::Active
            && view.analysis_mode == AnalysisViewMode::Perceptual
            && self.stateful_clock_token() == observed_token
            && self.published_pair() == pair
        {
            std::mem::take(&mut view.perceptual_timeline)
        } else {
            PerceptualDifferenceTimeline::default()
        };
        if status == SpectrumViewStatus::Active {
            for difference in differences {
                timeline.push(*difference);
            }
        } else {
            timeline.clear();
        }
        let perceptual_difference = timeline.newest().copied();
        *view = SpectrumViewSnapshot {
            status,
            analysis_mode: self.runtime.analysis_mode(),
            channel_mode: self.runtime.channel_mode(),
            channels: self.runtime.num_channels() as u8,
            difference: None,
            spectrum_timeline: Default::default(),
            post_spectrum: None,
            post_spectrum_history: Default::default(),
            perceptual_difference,
            perceptual_timeline: timeline,
            absolute_timeline: Default::default(),
            analysis_owner_names: Default::default(),
            analysis_occupied_slots: 0,
        };
        self.stamp_stateful_clock_under_view_lock(observed_token);
        self.post_stateful_publication[2].store(pair, Ordering::Release);
        true
    }
}
