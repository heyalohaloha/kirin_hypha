//! 2MIX facts for a screen with too many instances for all of them.
use super::{Cached, Level};
use serde::Serialize;

/// The same object with the one part a table shows.
#[derive(Serialize)]
struct Wire<'a> {
    version: u8,
    seq: u64,
    sampled_at_ms: u64,
    #[serde(skip_serializing_if = "Option::is_none")]
    level: &'a Option<Level>,
}

impl Cached {
    pub(in crate::watch_link) fn only_level(&self, only: bool) -> &Self {
        self.level_only.set(only);
        self
    }

    pub(super) fn render_level(&self, seq: u64) -> Option<String> {
        serde_json::to_string(&Wire {
            version: 1,
            seq,
            sampled_at_ms: self.sampled_at_ms,
            level: &self.sample.level,
        })
        .ok()
    }
}
