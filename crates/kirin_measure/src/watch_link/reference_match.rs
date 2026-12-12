//! Report Reference gain control and pre-Blind handoff states, not audio continuity.
use super::{Metadata, WatchMetadata};
use serde::Serialize;
use std::{
    sync::Arc,
    time::{Duration, Instant},
};

pub struct ReferenceMatchInput {
    pub revision: u64,
    pub role: u8,
    pub match_state: u8,
    pub lower_state: u8,
    pub handoff_source: u8,
    pub handoff_phase: u8,
    pub handoff_attempt: u64,
    pub gain: f64,
    pub peak_shortfall: f64,
    pub range_shortfall: f64,
    pub attenuation: f64,
}
#[derive(Serialize)]
struct Gain {
    state: &'static str,
    applied_gain_db: Option<f64>,
    peak_shortfall_db: Option<f64>,
    range_shortfall_db: Option<f64>,
}
#[derive(Serialize)]
struct Lower {
    lower_a_active: bool,
    attenuation_db: Option<f64>,
    return_state: &'static str,
}
#[derive(Serialize)]
struct Handoff {
    from_role: &'static str,
    to: &'static str,
    stage: &'static str,
    continuous: &'static str,
}
#[derive(Serialize)]
struct Wire {
    version: u8,
    reference_revision: u64,
    role: &'static str,
    status: Gain,
    attenuation: Lower,
    blind_handoff: Option<Handoff>,
}
pub(super) struct Stamp {
    at: Instant,
    revision: u64,
    role: u8,
    wire: CachedWire,
    expired: Option<(u64, Instant)>,
    without_handoff: Option<CachedWire>,
}

struct CachedWire {
    live: String,
    stopped: String,
}

impl CachedWire {
    fn encode(wire: &mut Wire) -> Option<Self> {
        let live = serde_json::to_string(wire)
            .ok()
            .filter(|v| v.len() <= 1536)?;
        let applied = wire.status.applied_gain_db.take();
        let range = wire.status.range_shortfall_db.take();
        let peak = wire.status.peak_shortfall_db;
        if wire.status.state != "ceiling_limit" {
            wire.status.peak_shortfall_db = None;
        }
        let stopped = serde_json::to_string(wire).ok().filter(|v| v.len() <= 1536);
        wire.status.applied_gain_db = applied;
        wire.status.range_shortfall_db = range;
        wire.status.peak_shortfall_db = peak;
        Some(Self {
            live,
            stopped: stopped?,
        })
    }
}

const FAILED_HANDOFF_LIFETIME: Duration = Duration::from_millis(1500);

impl ReferenceMatchInput {
    fn wire(self) -> Option<Wire> {
        let n = |v: f64, lo: f64, hi: f64| {
            (lo..=hi).contains(&v).then(|| {
                let n = (v * 100.0).round() / 100.0;
                if n == 0.0 {
                    0.0
                } else {
                    n
                }
            })
        };
        let role = match self.role {
            1 => "B",
            2 => "C",
            3 => "V",
            _ => return None,
        };
        let status = Gain {
            state: match self.match_state {
                1 => "fixed",
                2 => "following",
                3 => "ceiling_limit",
                4 => "source_level_unavailable",
                5 => "live_level_unavailable",
                6 => "original",
                _ => "waiting",
            },
            applied_gain_db: n(self.gain, -400.0, 400.0),
            peak_shortfall_db: n(self.peak_shortfall, 0.0, 400.0),
            range_shortfall_db: n(self.range_shortfall, -400.0, 400.0),
        };
        let attenuation = Lower {
            lower_a_active: self.lower_state == 1,
            attenuation_db: (self.lower_state == 1)
                .then(|| n(self.attenuation, -400.0, 0.0))
                .flatten(),
            return_state: match self.lower_state {
                1 => "held",
                2 => "returning",
                _ => "normal",
            },
        };
        let blind_handoff = match (self.handoff_source, self.handoff_phase) {
            (source @ (1 | 2), phase @ (1 | 2 | 3)) => Some(Handoff {
                from_role: if source == 1 { "B" } else { "C" },
                to: "VersionBlind",
                stage: match phase {
                    2 => "committing",
                    3 => "expired",
                    _ => "waiting_callback",
                },
                continuous: if phase == 3 { "failed" } else { "unknown" },
            }),
            _ => None,
        };
        Some(Wire {
            version: 1,
            reference_revision: self.revision,
            role,
            status,
            attenuation,
            blind_handoff,
        })
    }
}
enum HandoffDeadline {
    FirstObserved,
    Producer(Option<Instant>),
}

impl WatchMetadata {
    pub fn observe_reference_match(&self, input: Option<ReferenceMatchInput>) {
        self.observe_reference_match_at(input, HandoffDeadline::FirstObserved);
    }

    #[doc(hidden)]
    pub fn observe_reference_match_with_producer_deadline(
        &self,
        input: Option<ReferenceMatchInput>,
        deadline: Option<Instant>,
    ) {
        self.observe_reference_match_at(input, HandoffDeadline::Producer(deadline));
    }

    fn observe_reference_match_at(
        &self,
        input: Option<ReferenceMatchInput>,
        deadline: HandoffDeadline,
    ) {
        let Ok(mut row) = self.inner.lock() else {
            return;
        };
        let allowed = !row.blind && !self.blind_barrier.load(super::Ordering::Acquire);
        let now = Instant::now();
        let next = input.filter(|_| allowed).and_then(|mut p| {
            let expired = match (p.handoff_phase, p.handoff_attempt) {
                (3, 0) => {
                    p.handoff_phase = 0; // No source attempt means no failed-handoff evidence.
                    None
                }
                (3, attempt) => {
                    let proposed = match deadline {
                        HandoffDeadline::FirstObserved => now.checked_add(FAILED_HANDOFF_LIFETIME),
                        HandoffDeadline::Producer(until) => until,
                    };
                    let until = proposed.map(|until| {
                        row.last_expired_reference_handoff
                            .filter(|(id, _)| *id == attempt)
                            .map_or(until, |(_, previous)| until.min(previous))
                    });
                    if until.is_none_or(|until| now >= until) {
                        p.handoff_phase = 0;
                    }
                    until.map(|until| (attempt, until))
                }
                _ => None,
            };
            let revision = p.revision;
            let role = p.role;
            row.reference_lu
                .as_ref()
                .filter(|r| r.revision() == revision)?;
            let mut data = p.wire()?;
            let wire = CachedWire::encode(&mut data)?;
            let without_handoff = if expired.is_some() && data.blind_handoff.take().is_some() {
                Some(CachedWire::encode(&mut data)?)
            } else {
                None
            };
            Some(Arc::new(Stamp {
                at: now,
                revision,
                role,
                wire,
                expired,
                without_handoff,
            }))
        });
        if next.is_some() || row.reference_match.is_some() {
            let row = Arc::make_mut(&mut row);
            if let Some(expired) = next.as_ref().and_then(|value| value.expired) {
                // Clearing a projection (hidden/Blind/source edit) must not renew
                // the lifetime when the same controller attempt is visible again.
                row.last_expired_reference_handoff = Some(expired);
            }
            row.reference_match = next;
        }
    }
}
pub(super) fn append(
    wire: &mut String,
    row: &Metadata,
    now: Instant,
    max: usize,
    local_b_only: bool,
    live_signal: bool,
) {
    let Some(p) = row
        .reference_match
        .as_ref()
        .filter(|p| !local_b_only || p.role == 1)
    else {
        return;
    };
    const KEY: &str = ",\"reference_match\":";
    // A new status observation may refresh the whole facet shortly before a
    // failed handoff expires. Check that narrower lifetime again on send.
    let cached = p
        .without_handoff
        .as_ref()
        .filter(|_| p.expired.is_some_and(|(_, until)| now >= until))
        .unwrap_or(&p.wire);
    let json = if live_signal {
        &cached.live
    } else {
        &cached.stopped
    };
    if row
        .reference_lu
        .as_ref()
        .is_some_and(|lu| lu.revision() == p.revision)
        && now
            .checked_duration_since(p.at)
            .is_some_and(|age| age < Duration::from_millis(750))
        && wire.len() + KEY.len() + json.len() <= max
    {
        wire.pop();
        wire.push_str(KEY);
        wire.push_str(json);
        wire.push('}');
    }
}
