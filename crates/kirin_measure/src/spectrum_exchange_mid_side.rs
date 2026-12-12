use std::sync::TryLockError;
use std::time::{Duration, Instant};

use super::{cleanup_owned_request, SpectrumCoordinator, SpectrumViewStatus};
use crate::MidSideSpectrumFrame;

const PRESENTATION_HOLD: Duration = Duration::from_millis(250);

#[derive(Default)]
pub(super) struct MidSidePresentation {
    stamp: Option<(u64, u64, i64)>,
    advanced_at: Option<Instant>,
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::{SpectrumAnalyzer, SpectrumChannelMode, SpectrumRuntime, SPECTRUM_WINDOW_SIZE};
    use std::sync::Arc;

    fn frame(endpoint: i64) -> MidSideSpectrumFrame {
        let left = vec![0.25; SPECTRUM_WINDOW_SIZE];
        let right = vec![-0.125; SPECTRUM_WINDOW_SIZE];
        let mut analyzer = SpectrumAnalyzer::new(48_000).unwrap();
        let mid = analyzer
            .analyze_mode(&left, Some(&right), SpectrumChannelMode::Mid, endpoint, 1)
            .unwrap();
        let side = analyzer
            .analyze_mode(&left, Some(&right), SpectrumChannelMode::Side, endpoint, 1)
            .unwrap();
        MidSideSpectrumFrame::from_frames(mid, side).unwrap()
    }

    #[test]
    fn repeated_endpoint_expires_until_a_new_frame_arrives() {
        let runtime = SpectrumRuntime::new(48_000, crate::channel_layout::ChannelLayout::stereo());
        let coordinator = SpectrumCoordinator::new(48_000, Arc::clone(&runtime));
        let now = Instant::now();
        let first = frame(4_800);
        coordinator.store_mid_side_runtime_frame(Some(first.clone()), now);
        assert_eq!(
            coordinator.try_mid_side_view().unwrap().status,
            SpectrumViewStatus::Active
        );
        coordinator.store_mid_side_runtime_frame(
            Some(first),
            now + PRESENTATION_HOLD + Duration::from_millis(1),
        );
        let stale = coordinator.try_mid_side_view().unwrap();
        assert_eq!(stale.status, SpectrumViewStatus::WarmingUp);
        assert!(stale.frame.is_none());
        coordinator.store_mid_side_runtime_frame(
            Some(frame(6_400)),
            now + PRESENTATION_HOLD + Duration::from_millis(2),
        );
        assert_eq!(
            coordinator.try_mid_side_view().unwrap().status,
            SpectrumViewStatus::Active
        );
        coordinator.shutdown();
        runtime.shutdown_and_join();
    }
}

#[derive(Clone, Debug, Default, PartialEq)]
pub struct MidSideSpectrumViewSnapshot {
    pub status: SpectrumViewStatus,
    pub channels: u8,
    pub frame: Option<MidSideSpectrumFrame>,
    pub analysis_owner_names: [String; crate::ANALYSIS_SLOT_COUNT],
}

impl SpectrumCoordinator {
    pub fn try_mid_side_view(&self) -> Option<MidSideSpectrumViewSnapshot> {
        match self.mid_side_view.try_lock() {
            Ok(view) => Some(view.clone()),
            Err(TryLockError::WouldBlock) => None,
            Err(TryLockError::Poisoned(poisoned)) => Some(poisoned.into_inner().clone()),
        }
    }

    pub(super) fn store_mid_side_view(
        &self,
        status: SpectrumViewStatus,
        frame: Option<MidSideSpectrumFrame>,
    ) {
        if frame.is_none() {
            *self
                .mid_side_presentation
                .lock()
                .unwrap_or_else(|p| p.into_inner()) = MidSidePresentation::default();
        }
        let mut view = self.mid_side_view.lock().unwrap_or_else(|p| p.into_inner());
        *view = MidSideSpectrumViewSnapshot {
            status,
            channels: self.runtime.num_channels() as u8,
            frame,
            analysis_owner_names: Default::default(),
        };
    }

    fn store_mid_side_runtime_frame(&self, frame: Option<MidSideSpectrumFrame>, now: Instant) {
        let mut presentation = self
            .mid_side_presentation
            .lock()
            .unwrap_or_else(|p| p.into_inner());
        // New routing or a loop can complete a different aperture at the
        // same sample coordinate. Repeated polls of one aperture still
        // cannot renew its presentation lease.
        let stamp = frame
            .as_ref()
            .map(|f| (f.generation(), f.continuity, f.presentation_end_samples()));
        // A missed read can hide the frame but cannot erase its watermark.
        // Explicit scope retirement still clears the whole presentation.
        if let Some(stamp) = stamp.filter(|&stamp| Some(stamp) != presentation.stamp) {
            presentation.stamp = Some(stamp);
            presentation.advanced_at = Some(now);
        }
        let fresh = frame.is_some()
            && presentation.advanced_at.is_some_and(|advanced_at| {
                now.saturating_duration_since(advanced_at) < PRESENTATION_HOLD
            });
        drop(presentation);
        let mut view = self.mid_side_view.lock().unwrap_or_else(|p| p.into_inner());
        // Inside the view lock, as for the local Spectrum: see `store_view_with_post_spectrum`.
        let edge = self.runtime.spectrum_scope_edge();
        let frame = frame.filter(|frame| frame.generation() >= edge);
        let fresh = fresh && frame.is_some();
        *view = MidSideSpectrumViewSnapshot {
            status: if fresh {
                SpectrumViewStatus::Active
            } else {
                SpectrumViewStatus::WarmingUp
            },
            channels: self.runtime.num_channels() as u8,
            frame: if fresh { frame } else { None },
            analysis_owner_names: Default::default(),
        };
    }

    fn expire_mid_side_on_busy(&self, now: Instant) {
        let expired = self
            .mid_side_presentation
            .lock()
            .unwrap_or_else(|p| p.into_inner())
            .advanced_at
            .is_some_and(|at| now.saturating_duration_since(at) >= PRESENTATION_HOLD);
        if expired {
            let mut view = self.mid_side_view.lock().unwrap_or_else(|p| p.into_inner());
            if view.status == SpectrumViewStatus::Active {
                view.status = SpectrumViewStatus::WarmingUp;
                view.frame = None;
            }
        }
    }

    pub(super) fn store_mid_side_in_use(
        &self,
        analysis_owner_names: [String; crate::ANALYSIS_SLOT_COUNT],
    ) {
        let mut view = self.mid_side_view.lock().unwrap_or_else(|p| p.into_inner());
        *view = MidSideSpectrumViewSnapshot {
            status: SpectrumViewStatus::InUse,
            channels: self.runtime.num_channels() as u8,
            frame: None,
            analysis_owner_names,
        };
    }

    pub(super) fn post_mid_side_tick(&self, generation: u64) -> bool {
        let Some((enabled, retired)) = self.with_visible_post_session(generation, |slot| {
            if !self.runtime.mid_side_enabled() {
                return (false, None);
            }
            let retired = slot
                .take()
                .map(|session| (session.target, session.request_id));
            let enabled = self.set_active_runtime_enabled(crate::AnalysisViewMode::Spectrum, true);
            if !enabled {
                self.store_mid_side_view(SpectrumViewStatus::Unavailable, None);
            }
            (enabled, retired)
        }) else {
            return false;
        };
        if let Some((target, request_id)) = retired {
            cleanup_owned_request(target.as_ref(), request_id);
        }
        if !enabled {
            return false;
        }
        self.with_visible_post_session(generation, |_| {
            if !self.runtime.mid_side_enabled() {
                return false;
            }
            // The dedicated worker and its fallback may both reach this path.
            // Read under the same nonwaiting POST guard that orders publication:
            // a frame cloned earlier must not replace a newer frame or renew its lease.
            let frame = self.runtime.try_mid_side_frame();
            let now = self.clock_now();
            if let Some(frame) = frame {
                self.store_mid_side_runtime_frame(frame, now);
            } else {
                // Contention is not missing audio, but it is not a lease
                // renewal either. Keep only the still-fresh cached fact.
                self.expire_mid_side_on_busy(now);
            }
            true
        })
        .unwrap_or(false)
    }
}
