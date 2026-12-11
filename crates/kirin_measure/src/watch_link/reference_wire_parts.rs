//! Optional Reference extensions only after the prior Watch payload has fit.
use super::ReferenceMeters;
use std::sync::OnceLock;
use std::time::{Duration, Instant};

const METERS_CAP: &str = "\"reference_meters/1\"";
const FRESH: Duration = Duration::from_millis(1_500);

pub(super) struct StampedMeters {
    pub(super) value: ReferenceMeters,
    entered: Instant,
    json: OnceLock<Option<String>>,
}

impl StampedMeters {
    pub(super) fn new(value: ReferenceMeters) -> Self {
        Self {
            value,
            entered: Instant::now(),
            json: OnceLock::new(),
        }
    }

    // The writer serializes immutable snapshots outside the metadata lock.
    fn wire_json(&self) -> Option<&str> {
        self.json
            .get_or_init(|| serde_json::to_string(&self.value).ok())
            .as_deref()
    }

    fn live(&self, now: Instant) -> bool {
        now.checked_duration_since(self.entered)
            .is_some_and(|age| age < FRESH)
    }
}

#[derive(Clone, Copy, Default)]
pub(super) struct WireReference {
    sent_revision: Option<u64>,
}

pub(super) struct MetersOffer<'a> {
    pub(super) row: Option<&'a StampedMeters>,
    pub(super) revision: Option<u64>,
    pub(super) mix_selected: bool,
    pub(super) in_link_from: usize,
    pub(super) now: Instant,
    pub(super) max_bytes: usize,
}

impl WireReference {
    /// Publishes a new receipt or a same-RLU null. Budget omission leaves
    /// the last successful state unchanged, including an unsent withdrawal.
    pub(super) fn append(mut self, wire: &mut String, offer: MetersOffer<'_>) -> Self {
        let Some(revision) = offer.revision else {
            self.sent_revision = None;
            return self;
        };
        if self.sent_revision != Some(revision) {
            self.sent_revision = None;
        }
        if !offer.mix_selected {
            return self; // Never publish a companion without its actual legacy facet.
        }
        let live = offer
            .row
            .filter(|row| row.value.reference_revision == revision && row.live(offer.now));
        let (value, next) = if let Some(row) = live {
            let Some(json) = row.wire_json() else {
                return self;
            };
            (json, Some(revision))
        } else if self.sent_revision == Some(revision) {
            ("null", None)
        } else {
            return self;
        };
        if !append_extension(
            wire,
            offer.in_link_from,
            offer.max_bytes,
            "reference_meters",
            METERS_CAP,
            value,
        ) {
            return self;
        }
        self.sent_revision = next;
        self
    }
}

/// The extension must fit after the existing row is final. Capability and
/// value are admitted atomically; neither can displace a legacy facet.
pub(super) fn append_extension(
    wire: &mut String,
    in_link_from: usize,
    max_bytes: usize,
    name: &str,
    capability: &str,
    value: &str,
) -> bool {
    let field = format!(",\"{name}\":{value}");
    let Some(tail) = wire.get(in_link_from..) else {
        return false;
    };
    let Some(first) = tail.find("\"caps\":[") else {
        return false;
    };
    let first = in_link_from + first + "\"caps\":[".len();
    let Some(relative_end) = wire[first..].find(']') else {
        return false;
    };
    let extra = usize::from(relative_end != 0);
    if !wire.ends_with('}')
        || field.len() > 12_288
        || wire.len() + extra + capability.len() + field.len() > max_bytes
    {
        return false;
    }
    let at = first + relative_end;
    if extra == 1 {
        wire.insert(at, ',');
    }
    wire.insert_str(at + extra, capability);
    wire.insert_str(wire.len() - 1, &field);
    true
}
