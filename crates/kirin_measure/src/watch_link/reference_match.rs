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
    json: String,
    without_live: String,
    expired: Option<(u64, Instant)>,
}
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
impl WatchMetadata {
    pub fn observe_reference_match(&self, input: Option<ReferenceMatchInput>) {
        let Ok(mut row) = self.inner.lock() else {
            return;
        };
        let allowed = !row.blind && !self.blind_barrier.load(super::Ordering::Acquire);
        let now = Instant::now();
        let next = input.filter(|_| allowed).and_then(|mut p| {
            let expired = if p.handoff_phase == 3 && p.handoff_attempt != 0 {
                let (id, since) = row
                    .reference_match
                    .as_ref()
                    .and_then(|r| r.expired)
                    .filter(|(id, _)| *id == p.handoff_attempt)
                    .unwrap_or((p.handoff_attempt, now));
                if now.saturating_duration_since(since) >= Duration::from_millis(1500) {
                    p.handoff_phase = 0;
                }
                Some((id, since))
            } else {
                None
            };
            let revision = p.revision;
            let role = p.role;
            row.reference_lu
                .as_ref()
                .filter(|r| r.revision() == revision)?;
            let mut data = p.wire()?;
            let json = serde_json::to_string(&data)
                .ok()
                .filter(|v| v.len() <= 1536)?;
            data.status.applied_gain_db = None;
            data.status.range_shortfall_db = None;
            if data.status.state != "ceiling_limit" {
                data.status.peak_shortfall_db = None;
            }
            let without_live = serde_json::to_string(&data)
                .ok()
                .filter(|v| v.len() <= 1536)?;
            Some(Arc::new(Stamp {
                at: now,
                revision,
                role,
                json,
                without_live,
                expired,
            }))
        });
        if next.is_some() || row.reference_match.is_some() {
            Arc::make_mut(&mut row).reference_match = next;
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
    let json = if live_signal {
        &p.json
    } else {
        &p.without_live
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
