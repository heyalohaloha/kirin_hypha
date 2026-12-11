//! Optional Reference extensions only after the prior Watch payload has fit.
use super::ReferenceMeters;
use std::time::{Duration, Instant};

const METERS_CAP: &str = "\"reference_meters/1\"";
const FRESH: Duration = Duration::from_millis(1_500);

pub(super) struct StampedMeters {
    pub(super) value: ReferenceMeters,
    entered: Instant,
}

impl StampedMeters {
    pub(super) fn new(value: ReferenceMeters) -> Self {
        Self {
            value,
            entered: Instant::now(),
        }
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
            let Ok(json) = serde_json::to_string(&row.value) else {
                return self;
            };
            (json, Some(revision))
        } else if self.sent_revision == Some(revision) {
            ("null".to_owned(), None)
        } else {
            return self;
        };
        let field = format!(",\"reference_meters\":{value}");
        let Some(tail) = wire.get(offer.in_link_from..) else {
            return self;
        };
        let Some(first) = tail.find("\"caps\":[") else {
            return self;
        };
        let first = offer.in_link_from + first + "\"caps\":[".len();
        let Some(relative_end) = wire[first..].find(']') else {
            return self;
        };
        let cap = if relative_end == 0 {
            METERS_CAP.to_owned()
        } else {
            format!(",{METERS_CAP}")
        };
        if !wire.ends_with('}')
            || field.len() > 12_288
            || wire.len() + cap.len() + field.len() > offer.max_bytes
        {
            return self; // Never force out legacy link, mix, meter, or other facets.
        }
        wire.insert_str(first + relative_end, &cap);
        wire.insert_str(wire.len() - 1, &field);
        self.sent_revision = next;
        self
    }
}
