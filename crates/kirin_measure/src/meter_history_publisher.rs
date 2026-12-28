//! Change-driven history snapshots. Watch owns the lease; history is not a heartbeat.
//! This state belongs to the exchange (not its replaceable IO worker) and never touches RT.

use super::*;
use crate::watch_snapshot_lease::watch_bus::peer::{Kind, Relay};
use std::time::SystemTime;

#[derive(Debug, PartialEq, Eq)]
pub(super) struct FileStamp {
    len: u64,
    modified: SystemTime,
    #[cfg(unix)]
    identity: (u64, u64),
    #[cfg(not(unix))]
    identity: SystemTime,
}

impl FileStamp {
    pub(super) fn from_metadata(metadata: &fs::Metadata) -> Option<Self> {
        if !metadata.is_file() {
            return None;
        }
        #[cfg(unix)]
        use std::os::unix::fs::MetadataExt;
        Some(Self {
            len: metadata.len(),
            modified: metadata.modified().ok()?,
            #[cfg(unix)]
            identity: (metadata.dev(), metadata.ino()),
            #[cfg(not(unix))]
            identity: metadata.created().ok()?,
        })
    }

    fn read(path: &Path) -> Option<Self> {
        // A symlink or missing/replaced file must not inherit the previous publication cache.
        Self::from_metadata(&fs::symlink_metadata(path).ok()?)
    }

    pub(super) fn confirmed_write(written: &fs::Metadata, path: &Path) -> Option<Self> {
        // Windows last-write time may settle on close; confirm the identity and final size.
        let written = Self::from_metadata(written)?;
        let current = Self::read(path)?;
        #[cfg(unix)]
        let same = written == current;
        #[cfg(not(unix))]
        let same = written.identity == current.identity && written.len == current.len;
        same.then_some(current)
    }
}

struct Published {
    revision: (u64, u64, u64),
    pre_instance_id: String,
    daw_session_id: String,
    watch_owner_id: String,
    path: PathBuf,
    /// Absent: the POST has it from the open slot, and the file follows once a second.
    stamp: Option<FileStamp>,
    publication: Publication,
}

impl Published {
    fn still_there(&self) -> bool {
        self.stamp.is_none() || FileStamp::read(&self.path) == self.stamp
    }
}

#[derive(Default)]
pub(super) struct HistoryPublisher {
    published: Option<Published>,
    relay: Relay,
    w5: w5_exchange::Writer,
    #[cfg(test)]
    snapshots_built: usize,
    #[cfg(test)]
    snapshots_serialized: usize,
}

impl HistoryPublisher {
    pub(super) fn publish(
        &mut self,
        exchange: &MeterDeltaHistoryExchange,
        pre_instance_id: &str,
        daw_session_id: &str,
        watch_owner_id: &str,
        instance_dir: &Path,
    ) -> Result<(), String> {
        let now = std::time::Instant::now();
        self.relay.settle(now);
        // Serialize competing IO publishers before taking the session lock. A delayed older
        // snapshot cannot overtake a newer one; the audio thread never acquires this mutex.
        let session = exchange
            .meter_session
            .try_lock()
            .map_err(|_| "meter session busy".to_string())?;
        let w5 = self
            .w5
            .stage(&session, pre_instance_id, daw_session_id, watch_owner_id);
        let revision = session.history_publication_revision();
        let span = session.time_source_span();
        let time_key = span.valid().then(|| (span, session.time_latest_observed()));
        let unchanged = self.published.as_ref().filter(|last| {
            last.revision == revision
                && last
                    .publication
                    .time
                    .as_ref()
                    .map(|time| (time.span, time.points.last().map(|point| point.observed)))
                    == time_key
                && last.publication.clock_policy == exchange.clock_policy()
                && last.pre_instance_id == pre_instance_id
                && last.daw_session_id == daw_session_id
                && last.watch_owner_id == watch_owner_id
                && last.path.parent() == Some(instance_dir)
        });
        if let Some(last) = unchanged {
            // Do not hold the measurement mutex across any filesystem operation.
            drop(session);
            if last.still_there() {
                self.w5.write(instance_dir, w5);
                return Ok(());
            }
            // Reacquire and capture the current revision after disappearance/replacement.
            self.published = None;
            return self.publish(
                exchange,
                pre_instance_id,
                daw_session_id,
                watch_owner_id,
                instance_dir,
            );
        }
        let snapshot = session.snapshot();
        // Unassigned declarations belong to the unchanged legacy publication contract.
        // A qualified raw tail must be coherent; never hide its inconsistency as legacy data.
        let time = if span.valid() {
            let time = TimePublication {
                span,
                points: session
                    .time_raw_tail(METER_HISTORY_EXCHANGE_POINTS)
                    .into_iter()
                    .map(|p| p.wire)
                    .collect(),
            };
            if !time.valid() {
                return Err("TIME tail differs from its declared span".into());
            }
            Some(time)
        } else {
            None
        };
        let passes = session.recent_passes();
        let points = session
            .recent_history(MeterHistoryResolution::Hz10, METER_HISTORY_EXCHANGE_POINTS)
            .into_iter()
            .filter_map(|entry| WirePoint::from_history(entry, &passes))
            .collect();
        let content_windows = session
            .recent_content_windows(METER_HISTORY_EXCHANGE_POINTS)
            .into_iter()
            .map(|point| {
                ContentWirePoint::from_observation(
                    point,
                    snapshot.measurement_epoch,
                    revision.0,
                    snapshot.generation,
                )
            })
            .collect();
        drop(session);
        self.w5.write(instance_dir, w5);
        #[cfg(test)]
        {
            self.snapshots_built += 1;
        }
        let publication = Publication {
            schema: METER_HISTORY_EXCHANGE_SCHEMA,
            pre_instance_id: pre_instance_id.into(),
            watch_owner_id: watch_owner_id.into(),
            daw_session_id: daw_session_id.into(),
            sample_rate: exchange.sample_rate,
            layout: exchange.layout.clone(),
            clock_policy: exchange.clock_policy(),
            points,
            content_windows,
            time,
            psr_window_ms: Some(3000),
        };
        let path = instance_dir.join(METER_HISTORY_EXCHANGE_FILE);
        // Legacy unsupported clocks can leave the exact wire tail unchanged. Qualified TIME
        // still publishes completed raw absence facts even if legacy history did not advance.
        if let Some(last) = self.published.as_mut() {
            if last.path == path
                && (last.revision.0, last.revision.1) == (revision.0, revision.1)
                && last.publication == publication
                && last.still_there()
            {
                last.revision = revision;
                return Ok(());
            }
        }
        #[cfg(test)]
        {
            self.snapshots_serialized += 1;
        }
        let bytes = serde_json::to_vec(&publication).map_err(|error| error.to_string())?;
        if bytes.len() as u64 > MAX_EXCHANGE_BYTES {
            return Err("meter history exchange exceeds byte limit".into());
        }
        let stamp = match self.relay.send(&path, Kind::History, bytes, now) {
            Ok(()) => Some(None),
            Err(bytes) => {
                let written = crate::atomic_file::write_bytes_atomic_metadata(&path, &bytes)
                    .map_err(|error| error.to_string())?;
                // Commit only after success, and only for our own file. On Windows last-write
                // time may settle on close, so capture the final stamp after confirming file
                // identity.
                FileStamp::confirmed_write(&written, &path).map(Some)
            }
        };
        self.published = stamp.map(|stamp| Published {
            revision,
            pre_instance_id: pre_instance_id.into(),
            daw_session_id: daw_session_id.into(),
            watch_owner_id: watch_owner_id.into(),
            path,
            stamp,
            publication,
        });
        Ok(())
    }
}

#[cfg(test)]
#[path = "meter_history_publisher_tests.rs"]
mod tests;
