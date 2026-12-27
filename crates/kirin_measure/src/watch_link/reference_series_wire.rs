//! B/V independent publication cursors. Staged data is already owned and encoded.
use super::reference_series::{SeriesState, VersionPacket, ASSEMBLY};
use super::reference_wire_parts::append_extension;
use super::ReferenceBalance;
use std::{sync::Arc, time::Instant};

const BALANCE: (&str, &str) = ("reference_balance", "\"reference_balance/1\"");
const VERSION: (&str, &str) = ("reference_version", "\"reference_version/1\"");

#[derive(Clone)]
enum Source {
    Balance(Arc<ReferenceBalance>),
    Version(Arc<VersionPacket>),
}
impl Source {
    fn revision(&self) -> u64 {
        match self {
            Self::Balance(value) => value.reference_revision,
            Self::Version(value) => value.reference_revision,
        }
    }

    fn same_control(&self, other: &Self) -> bool {
        match (self, other) {
            (Self::Balance(a), Self::Balance(b)) => a.key == b.key,
            (Self::Version(a), Self::Version(b)) => a.key.same_control(&b.key),
            _ => false,
        }
    }

    fn single(&self) -> Option<&str> {
        match self {
            Self::Balance(value) => value.single.as_deref(),
            Self::Version(_) => None,
        }
    }

    fn pieces(&self) -> &[String] {
        match self {
            Self::Balance(value) => &value.split,
            Self::Version(value) => &value.pieces,
        }
    }
}

#[derive(Clone)]
struct Transfer {
    source: Source,
    first: Instant,
    index: usize,
}

#[derive(Clone, Default)]
struct Cursor {
    last: Option<Source>,
    active: Option<Transfer>,
    barrier: u64,
}

#[derive(Clone, Default)]
pub(super) struct SeriesWire {
    balance: Cursor,
    version: Cursor,
}

pub(super) struct SeriesOffer<'a> {
    pub(super) source: &'a SeriesState,
    pub(super) revision: Option<u64>,
    pub(super) mix_selected: bool,
    pub(super) in_link_from: usize,
    pub(super) now: Instant,
    pub(super) max_bytes: usize,
}

impl Cursor {
    fn push(
        &mut self,
        wire: &mut String,
        offer: &SeriesOffer<'_>,
        names: (&str, &str),
        available: Option<Source>,
        barrier: u64,
    ) {
        let Some(revision) = offer.revision else {
            *self = Self::default();
            return;
        };
        if self
            .last
            .as_ref()
            .is_some_and(|prior| prior.revision() != revision)
        {
            *self = Self::default();
        }
        if !offer.mix_selected {
            return;
        }
        let fits = |wire: &mut String, value| {
            append_extension(
                wire,
                offer.in_link_from,
                offer.max_bytes,
                names.0,
                names.1,
                value,
            )
        };
        // A clear can be followed by new data before the writer's next
        // wake. Never miss the explicit withdrawal or finish old fragments.
        if self.barrier != barrier {
            self.active = None;
            if self.last.is_some() {
                if fits(wire, "null") {
                    self.last = None;
                    self.barrier = barrier;
                }
                return;
            }
            self.barrier = barrier;
        }
        let available = available.filter(|item| item.revision() == revision);
        if self.last.as_ref().is_some_and(|prior| {
            available
                .as_ref()
                .is_none_or(|item| !prior.same_control(item))
        }) {
            self.active = None;
            if fits(wire, "null") {
                self.last = None;
            }
            return;
        }
        let Some(source) = available else {
            self.active = None;
            return;
        };
        if self.active.as_ref().is_some_and(|active| {
            offer
                .now
                .checked_duration_since(active.first)
                .is_none_or(|age| age >= ASSEMBLY)
        }) {
            self.active = None;
        }
        if let Some(active) = &mut self.active {
            if fits(wire, &active.source.pieces()[active.index]) {
                active.index += 1;
                if active.index == active.source.pieces().len() {
                    self.active = None;
                }
            }
            return;
        }
        if source.single().is_some_and(|single| fits(wire, single)) {
            self.last = Some(source);
            return;
        }
        if !source
            .pieces()
            .first()
            .is_some_and(|piece| fits(wire, piece))
        {
            return;
        }
        if source.pieces().len() > 1 {
            self.active = Some(Transfer {
                source: source.clone(),
                first: offer.now,
                index: 1,
            });
        }
        self.last = Some(source);
    }
}

impl SeriesWire {
    pub(super) fn append(&mut self, wire: &mut String, offer: SeriesOffer<'_>) {
        let balance = offer
            .source
            .balance
            .as_ref()
            .filter(|stamp| stamp.live(offer.now))
            .map(|stamp| Source::Balance(Arc::clone(&stamp.value)));
        let version = offer
            .source
            .version
            .as_ref()
            .filter(|stamp| stamp.live(offer.now))
            .map(|stamp| Source::Version(Arc::clone(&stamp.value)));
        self.balance
            .push(wire, &offer, BALANCE, balance, offer.source.balance_barrier);
        self.version
            .push(wire, &offer, VERSION, version, offer.source.version_barrier);
    }
}
