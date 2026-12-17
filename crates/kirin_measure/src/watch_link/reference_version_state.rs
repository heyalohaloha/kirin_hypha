//! The selected Version's local owner, alignment and admission, never its fingerprint or source.
use super::{Metadata, WatchMetadata};
use serde::Serialize;
use std::{
    borrow::Cow,
    sync::Arc,
    time::{Duration, Instant},
};

#[derive(Clone, Copy)]
pub struct ReferenceVersionStateInput {
    pub revision: u64,
    pub selected_key: u64,
    pub audible_key: u64,
    pub candidate_key: u64,
    pub candidate_rank: u32,
    pub confidence: f64,
    pub start: i64,
    pub end: i64,
    pub rate: u32,
    pub media_remaining_ms: u32,
    pub selection: u8,
    pub alignment: u8,
    pub auto_state: u8,
    pub switching: u8,
    pub whole_selection: u8,
    pub media_state: u8,
    pub content_match: u8,
}
#[derive(Clone, Serialize)]
struct Selected {
    selected_version_state: &'static str,
    alignment: &'static str,
    version_key: Option<String>,
}
#[derive(Clone, Serialize)]
struct Auto {
    auto_phase: &'static str,
    candidate_key: Option<String>,
    rank: Option<u32>,
    confidence: Option<f64>,
}
#[derive(Clone, Serialize)]
struct Switch {
    switch_state: &'static str,
    active_version_key: Option<String>,
    selected_version_key: Option<String>,
}
#[derive(Clone, Serialize)]
struct Whole {
    whole_selection: &'static str,
    start_sample: Option<i64>,
    end_sample_exclusive: Option<i64>,
    source_rate_hz: Option<u32>,
}
#[derive(Clone, Serialize)]
struct Media {
    reattach_state: &'static str,
    remaining_ms: Option<u32>,
}
#[derive(Clone, Serialize)]
struct Wire {
    version: u8,
    reference_revision: u64,
    selection: Selected,
    auto: Auto,
    switching: Switch,
    whole_selection: Whole,
    reattach: Media,
    content_match: &'static str,
}
pub(super) struct Stamp {
    at: Instant,
    revision: u64,
    json: String,
    without_live: String,
    timed_media: Option<(Instant, Wire)>,
}

impl Stamp {
    fn json_at(&self, now: Instant, live_signal: bool) -> Option<Cow<'_, str>> {
        let Some((deadline, source)) = self.timed_media.as_ref() else {
            let cached = if live_signal {
                &self.json
            } else {
                &self.without_live
            };
            return Some(Cow::Borrowed(cached));
        };
        let remaining = deadline.checked_duration_since(now)?.as_millis();
        if remaining == 0 {
            // Do not replay a waiting/verified state after its actual authority expired.
            return None;
        }
        let mut wire = source.clone();
        wire.reattach.remaining_ms = u32::try_from(remaining).ok();
        if !live_signal {
            wire.switching.active_version_key = None;
        }
        serde_json::to_string(&wire)
            .ok()
            .filter(|json| json.len() <= 2048)
            .map(Cow::Owned)
    }
}
impl ReferenceVersionStateInput {
    fn wire(self, opened: u64) -> Wire {
        let key = |id| super::reference_opaque::key(opened, id);
        let range = ((8000..=384_000).contains(&self.rate)
            && self.start >= 0
            && self.end > self.start
            && self.end <= 9_007_199_254_740_991)
            .then_some((self.start, self.end, self.rate));
        let candidate = key(self.candidate_key).zip(
            (1..=128)
                .contains(&self.candidate_rank)
                .then_some(self.candidate_rank),
        );
        Wire {
            version: 1,
            reference_revision: self.revision,
            selection: Selected {
                selected_version_state: match self.selection {
                    1 => "manual",
                    2 => "auto",
                    _ => "none",
                },
                alignment: match self.alignment {
                    1 => "candidate",
                    2 => "ready",
                    3 => "wait",
                    _ => "none",
                },
                version_key: key(self.selected_key),
            },
            auto: Auto {
                auto_phase: match self.auto_state {
                    1 => "matched",
                    2 => "held",
                    3 => "no_match",
                    _ => "searching",
                },
                candidate_key: candidate.as_ref().map(|v| v.0.clone()),
                rank: candidate.as_ref().map(|v| v.1),
                confidence: candidate.and((0.0..=1.0).contains(&self.confidence).then(|| {
                    let value = (self.confidence * 10000.0).round() / 10000.0;
                    if value == 0.0 {
                        0.0
                    } else {
                        value
                    }
                })),
            },
            switching: Switch {
                switch_state: match self.switching {
                    1 => "ready",
                    2 => "preparing",
                    3 => "return",
                    4 => "expired",
                    _ => "none",
                },
                active_version_key: key(self.audible_key),
                selected_version_key: key(self.selected_key),
            },
            whole_selection: Whole {
                whole_selection: match self.whole_selection {
                    1 => "whole",
                    2 => "detail",
                    3 => "follow",
                    _ => "none",
                },
                start_sample: range.map(|v| v.0),
                end_sample_exclusive: range.map(|v| v.1),
                source_rate_hz: range.map(|v| v.2),
            },
            reattach: Media {
                reattach_state: match self.media_state {
                    1 => "wait",
                    2 => "verified",
                    3 => "resumed",
                    4 => "manual",
                    _ => "none",
                },
                remaining_ms: (matches!(self.media_state, 1 | 2)
                    && self.media_remaining_ms <= 120000
                    && self.media_remaining_ms != u32::MAX)
                    .then_some(self.media_remaining_ms),
            },
            content_match: match self.content_match {
                1 => "verified",
                2 => "different",
                _ => "unavailable",
            },
        }
    }
}
impl WatchMetadata {
    pub fn observe_reference_version_state(&self, input: Option<ReferenceVersionStateInput>) {
        let Ok(mut row) = self.inner.lock() else {
            return;
        };
        let allowed = !row.blind && !self.blind_barrier.load(super::Ordering::Acquire);
        let next = input
            .filter(|p| {
                allowed
                    && row
                        .reference_lu
                        .as_ref()
                        .is_some_and(|r| r.revision() == p.revision)
            })
            .and_then(|p| {
                let at = Instant::now();
                let revision = p.revision;
                let mut data = p.wire(row.opened?);
                let json = serde_json::to_string(&data)
                    .ok()
                    .filter(|v| v.len() <= 2048)?;
                let timed_media = data
                    .reattach
                    .remaining_ms
                    .and_then(|ms| at.checked_add(Duration::from_millis(u64::from(ms))))
                    .map(|deadline| (deadline, data.clone()));
                data.switching.active_version_key = None;
                let without_live = serde_json::to_string(&data)
                    .ok()
                    .filter(|v| v.len() <= 2048)?;
                Some(Arc::new(Stamp {
                    at,
                    revision,
                    json,
                    without_live,
                    timed_media,
                }))
            });
        if next.is_some() || row.reference_version_state.is_some() {
            Arc::make_mut(&mut row).reference_version_state = next;
        }
    }
}
pub(super) fn append(
    wire: &mut String,
    row: &Metadata,
    now: Instant,
    max: usize,
    live_signal: bool,
) {
    let Some(p) = row.reference_version_state.as_ref() else {
        return;
    };
    if !row
        .reference_lu
        .as_ref()
        .is_some_and(|lu| lu.revision() == p.revision)
        || !now
            .checked_duration_since(p.at)
            .is_some_and(|age| age < Duration::from_millis(750))
    {
        return;
    }
    let Some(json) = p.json_at(now, live_signal) else {
        return;
    };
    const KEY: &str = ",\"reference_version_state\":";
    if wire.len() + KEY.len() + json.len() <= max {
        wire.pop();
        wire.push_str(KEY);
        wire.push_str(&json);
        wire.push('}');
    }
}
