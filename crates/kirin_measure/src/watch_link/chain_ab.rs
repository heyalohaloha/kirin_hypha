//! Read-only observation of a named live A/B chain. No command or signal content.
use super::{Metadata, WatchMetadata};
use serde::Serialize;
use std::{
    sync::Arc,
    time::{Duration, Instant},
};

#[derive(Clone, Copy)]
pub struct ChainAbInput {
    pub opaque_pre2: u64,
    pub format_epoch: u64,
    pub rate: u32,
    pub channels: u8,
    pub availability: u8,
    pub placement: u8,
    pub phase: u8,
    pub reason: u8,
    pub side: u8,
    pub audio_qualified: bool,
    pub format_state: u8,
    pub return_state: u8,
    pub tail_proof: u8,
}
#[derive(Serialize)]
struct Pre {
    pre2_state: &'static str,
    pre2_key: Option<String>,
    placement: &'static str,
}
#[derive(Serialize)]
struct Start {
    phase: &'static str,
    reason: Option<&'static str>,
}
#[derive(Serialize)]
struct Side {
    active_side: &'static str,
    labels: [&'static str; 2],
    qualified_audio_state: &'static str,
}
#[derive(Serialize)]
struct External {
    external_route_phase: &'static str,
    loop_delay: Option<u64>,
}
#[derive(Serialize)]
struct Format {
    format_state: &'static str,
    sample_rate_hz: u32,
    channels: u8,
    format_epoch: u64,
}
#[derive(Serialize)]
struct Return {
    return_state: &'static str,
    tail_ended: Option<bool>,
}
#[derive(Serialize)]
struct Wire {
    version: u8,
    state: Pre,
    start_phase: Start,
    active_side: Side,
    external_state: External,
    format_state: Format,
    r#return: Return,
}
pub(super) struct Stamp {
    at: Instant,
    json: String,
    without_live: String,
}
impl ChainAbInput {
    fn wire(self) -> Option<Wire> {
        if !matches!(self.channels, 1 | 2)
            || !(8000..=384_000).contains(&self.rate)
            || !(1..=9_007_199_254_740_991).contains(&self.format_epoch)
        {
            return None;
        }
        let reason = match self.reason {
            1 => "placement_unconfirmed",
            2 => "pre_unavailable",
            3 => "comparison_busy",
            4 => "format_changed",
            5 => "return_pending",
            6 => "timing_unconfirmed",
            7 => "host_not_live",
            8 => "unsupported_layout",
            9 => "pre1_missing",
            10 => "pre_multimono",
            _ => "",
        };
        Some(Wire {
            version: 1,
            state: Pre {
                pre2_state: match self.availability {
                    1 => "available",
                    2 => "in_use",
                    3 => "wait",
                    _ => "none",
                },
                pre2_key: (self.opaque_pre2 != 0).then(|| format!("{:016x}", self.opaque_pre2)),
                placement: match self.placement {
                    1 => "needs_confirmation",
                    2 => "confirmed",
                    _ => "unknown",
                },
            },
            start_phase: Start {
                phase: match self.phase {
                    1 => "waiting",
                    2 => "ready",
                    3 => "active",
                    4 => "refused",
                    _ => "none",
                },
                reason: (!reason.is_empty()).then_some(reason),
            },
            active_side: Side {
                active_side: match self.side {
                    1 => "a",
                    2 => "b",
                    3 => "live",
                    _ => "none",
                },
                labels: ["A", "B"],
                qualified_audio_state: if self.audio_qualified {
                    "qualified"
                } else {
                    "unknown"
                },
            },
            external_state: External {
                external_route_phase: "not_verified",
                loop_delay: None,
            },
            format_state: Format {
                format_state: match self.format_state {
                    1 => "matched",
                    2 => "changed",
                    3 => "blocked",
                    _ => "unknown",
                },
                sample_rate_hz: self.rate,
                channels: self.channels,
                format_epoch: self.format_epoch,
            },
            r#return: Return {
                return_state: match self.return_state {
                    1 => "tail",
                    2 => "return_pending",
                    3 => "live",
                    4 => "fault",
                    _ => "none",
                },
                tail_ended: match self.tail_proof {
                    1 => Some(false),
                    2 => Some(true),
                    _ => None,
                },
            },
        })
    }
}
impl WatchMetadata {
    pub fn observe_chain_ab(&self, input: Option<ChainAbInput>) {
        let Ok(mut row) = self.inner.lock() else {
            return;
        };
        let allowed = row.opened.is_some()
            && !row.blind
            && !self.blind_barrier.load(super::Ordering::Acquire);
        let data = input
            .filter(|_| allowed)
            .and_then(ChainAbInput::wire)
            .and_then(|mut wire| {
                let json = serde_json::to_string(&wire)
                    .ok()
                    .filter(|v| v.len() <= 1536)?;
                wire.active_side.active_side = "none";
                wire.active_side.qualified_audio_state = "unknown";
                if wire.start_phase.phase == "active" {
                    wire.start_phase.phase = "waiting";
                    wire.start_phase.reason = Some("host_not_live");
                }
                let without_live = serde_json::to_string(&wire)
                    .ok()
                    .filter(|v| v.len() <= 1536)?;
                Some(Arc::new(Stamp {
                    at: Instant::now(),
                    json,
                    without_live,
                }))
            });
        if data.is_some() || row.chain_ab.is_some() {
            Arc::make_mut(&mut row).chain_ab = data;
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
    let Some(p) = row.chain_ab.as_ref() else {
        return;
    };
    const KEY: &str = ",\"chain_ab\":";
    let json = if live_signal {
        &p.json
    } else {
        &p.without_live
    };
    if now
        .checked_duration_since(p.at)
        .is_some_and(|age| age < Duration::from_millis(600))
        && wire.len() + KEY.len() + json.len() <= max
    {
        wire.pop();
        wire.push_str(KEY);
        wire.push_str(json);
        wire.push('}');
    }
}
