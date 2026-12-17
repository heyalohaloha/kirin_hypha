use super::*;
use std::sync::TryLockError;

impl SpectrumRuntime {
    /// The exchange may preserve its own current POST view during contention, but
    /// an empty, retired or poisoned history is not evidence of contention.
    pub(crate) fn read_history_for_exchange(&self) -> SpectrumHistoryRead {
        let identity = self.current_snapshot_identity();
        if identity.stream_generation == 0 {
            return SpectrumHistoryRead::Unavailable;
        }
        let snapshot = match self.history.try_lock() {
            Ok(snapshot) => snapshot.clone(),
            Err(TryLockError::WouldBlock) if self.spectrum_history_is_current(identity) => {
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
        SpectrumHistoryRead::Ready {
            history: snapshot.value,
            clock: super::super::ingress::definition_clock_kind(identity.clock_definition),
            identity,
            written_at: snapshot.spectrum_written_at,
        }
    }

    pub(crate) fn spectrum_history_is_current(&self, identity: SnapshotIdentity) -> bool {
        identity == self.current_snapshot_identity()
    }
}
