use super::*;
use std::sync::TryLockError;

impl SpectrumRuntime {
    /// The exchange may preserve its own current POST view during contention, but
    /// an empty, retired or poisoned history is not evidence of contention.
    pub(crate) fn read_history_for_exchange(&self) -> SpectrumHistoryRead {
        let gap = self.pcm_gap_sequence.load(Ordering::Acquire);
        if !self.pcm_gap_still_current(gap) {
            return SpectrumHistoryRead::Unavailable;
        }
        let identity = self.current_snapshot_identity();
        if identity.stream_generation == 0 {
            return SpectrumHistoryRead::Unavailable;
        }
        let snapshot = match self.history.try_lock() {
            Ok(snapshot) => snapshot.clone(),
            Err(TryLockError::WouldBlock)
                if self.pcm_gap_still_current(gap)
                    && self.spectrum_history_is_current(identity) =>
            {
                return SpectrumHistoryRead::Busy(identity);
            }
            Err(_) => return SpectrumHistoryRead::Unavailable,
        };
        if !self.spectrum_history_is_current(identity)
            || (snapshot.value.newest().is_some()
                && (snapshot.identity != identity
                    || snapshot
                        .value
                        .local_origin_epoch()
                        .is_some_and(|epoch| !self.lap_origin_epoch_is_current(epoch))))
        {
            return SpectrumHistoryRead::Unavailable;
        }
        let clock = self.observed_clock_for_snapshot(identity);
        if !self.pcm_gap_still_current(gap) || !self.spectrum_history_is_current(identity) {
            return SpectrumHistoryRead::Unavailable;
        }
        SpectrumHistoryRead::Ready {
            history: snapshot.value,
            clock,
            identity,
            written_at: snapshot.spectrum_written_at,
        }
    }

    pub(crate) fn current_local_render_spectrum_observation(&self) -> bool {
        let identity = self.current_snapshot_identity();
        identity.stream_generation != 0 && self.current_local_render_spectrum(identity)
    }

    pub(crate) fn current_local_render_spectrum(&self, identity: SnapshotIdentity) -> bool {
        crate::spectrum_runtime::ingress::definition_is_local_render(identity.clock_definition)
            && self.local_render_pcm_selection.load(Ordering::Acquire) == identity.selection
            && self.latest_presentation_end().is_some()
            && self.spectrum_history_is_current(identity)
    }

    pub(crate) fn local_render_spectrum_was_withdrawn(&self) -> bool {
        let identity = self.current_snapshot_identity();
        let withdrawn = self
            .local_render_withdrawn_selection
            .load(Ordering::Acquire);
        withdrawn != 0
            && withdrawn == identity.selection
            && self.latest_presentation_end().is_none()
            && self.spectrum_history_is_current(identity)
    }

    pub(crate) fn spectrum_history_is_current(&self, identity: SnapshotIdentity) -> bool {
        identity == self.current_snapshot_identity()
    }
}
