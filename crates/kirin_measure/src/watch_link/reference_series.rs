//! Message-thread staging. A received V fragment is never an available view.
use super::reference_version::VersionKey;
use super::{ReferenceBalance, ReferenceVersionPart};
use std::{
    sync::Arc,
    time::{Duration, Instant},
};

const FRESH: Duration = Duration::from_millis(1500);
pub(super) const ASSEMBLY: Duration = Duration::from_millis(2500);

pub(super) struct Stamped<T> {
    pub(super) value: Arc<T>,
    entered: Instant,
}
impl<T> Stamped<T> {
    pub(super) fn live(&self, now: Instant) -> bool {
        now.checked_duration_since(self.entered)
            .is_some_and(|age| age < FRESH)
    }
}

#[derive(Clone)]
struct PendingVersion {
    value: VersionPacket,
    first: Instant,
    expected: u32,
}

#[derive(Clone)]
pub(super) struct VersionPacket {
    pub(super) reference_revision: u64,
    pub(super) snapshot_revision: u64,
    pub(super) key: VersionKey,
    pub(super) pieces: Vec<String>,
}

#[derive(Clone, Default)]
pub(super) struct SeriesState {
    pub(super) balance: Option<Arc<Stamped<ReferenceBalance>>>,
    pub(super) version: Option<Arc<Stamped<VersionPacket>>>,
    assembling: Option<Arc<PendingVersion>>,
    balance_floor: u64,
    version_floor: u64,
}

impl SeriesState {
    pub(super) fn set_balance(
        &mut self,
        input: Option<ReferenceBalance>,
        revision: Option<u64>,
        now: Instant,
    ) -> bool {
        let Some(value) = input else {
            self.balance = None;
            return true;
        };
        if Some(value.reference_revision) != revision
            || value.snapshot_revision < self.balance_floor
        {
            self.balance = None;
            return false;
        }
        if value.snapshot_revision == self.balance_floor {
            if let Some(prior) = self.balance.as_ref().filter(|prior| {
                prior.value.key == value.key
                    && prior.value.single == value.single
                    && prior.value.split == value.split
            }) {
                let value = Arc::clone(&prior.value);
                self.balance = Some(Arc::new(Stamped {
                    value,
                    entered: now,
                }));
                return true;
            }
            self.balance = None;
            return false; // A withdrawn or changed snapshot cannot be revived under the same number.
        }
        self.balance_floor = value.snapshot_revision;
        self.balance = Some(Arc::new(Stamped {
            value: Arc::new(value),
            entered: now,
        }));
        true
    }

    pub(super) fn set_version(
        &mut self,
        input: Option<ReferenceVersionPart>,
        revision: Option<u64>,
        now: Instant,
    ) -> bool {
        let Some(part) = input else {
            self.assembling = None;
            self.version = None;
            return true;
        };
        let matches = |packet: &VersionPacket| {
            packet.reference_revision == part.reference_revision
                && packet.snapshot_revision == part.snapshot_revision
                && packet.key == part.key
        };
        if Some(part.reference_revision) != revision || part.snapshot_revision < self.version_floor
        {
            self.assembling = None;
            self.version = None;
            return false;
        }
        if let Some(old) = self.version.as_ref().filter(|old| matches(&old.value)) {
            if old.value.pieces.get(part.index as usize) == Some(&part.json) {
                let value = Arc::clone(&old.value);
                self.version = Some(Arc::new(Stamped {
                    value,
                    entered: now,
                }));
                return true;
            }
            self.version = None;
            return false;
        }
        if part.snapshot_revision > self.version_floor {
            self.version_floor = part.snapshot_revision;
            self.assembling = None;
            if self
                .version
                .as_ref()
                .is_some_and(|old| !old.value.key.same_control(&part.key))
            {
                self.version = None;
            }
            if part.index != 0 {
                self.version = None;
                return false;
            }
            self.assembling = Some(Arc::new(PendingVersion {
                value: VersionPacket {
                    reference_revision: part.reference_revision,
                    snapshot_revision: part.snapshot_revision,
                    key: part.key.clone(),
                    pieces: Vec::with_capacity(part.count as usize),
                },
                first: now,
                expected: part.count,
            }));
        }
        let Some(pending) = self.assembling.as_mut() else {
            self.version = None;
            return false;
        };
        let open = now
            .checked_duration_since(pending.first)
            .is_some_and(|age| age < ASSEMBLY);
        if !open
            || !matches(&pending.value)
            || pending.expected != part.count
            || part.index as usize > pending.value.pieces.len()
        {
            self.assembling = None;
            self.version = None;
            return false;
        }
        let pending = Arc::make_mut(pending);
        if let Some(prior) = pending.value.pieces.get(part.index as usize) {
            if *prior == part.json {
                return true;
            }
            self.assembling = None;
            self.version = None;
            return false;
        }
        pending.value.pieces.push(part.json);
        if pending.value.pieces.len() == pending.expected as usize {
            let value = Arc::new(pending.value.clone());
            self.assembling = None;
            self.version = Some(Arc::new(Stamped {
                value,
                entered: now,
            }));
        }
        true
    }
}
