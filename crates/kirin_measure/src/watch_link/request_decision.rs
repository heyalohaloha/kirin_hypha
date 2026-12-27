//! What a verified request may do now: the reply codes and the order of refusals.
use super::*;

#[derive(Clone, Copy, Debug, Serialize, PartialEq, Eq)]
#[serde(rename_all = "snake_case")]
pub enum Code {
    Applied,
    NotTarget,
    Expired,
    Duplicate,
    Unsupported,
    Off,
    #[serde(rename = "busy_keep")]
    BusyRecord,
    BusyListen,
    BusyBlind,
    BusyOffline,
    BusyRestore,
    BusyUser,
    Closed,
    Invalid,
}

impl Code {
    pub(crate) fn from_u8(code: u8) -> Option<Self> {
        [
            Self::Applied,
            Self::NotTarget,
            Self::Expired,
            Self::Duplicate,
            Self::Unsupported,
            Self::Off,
            Self::BusyRecord,
            Self::BusyListen,
            Self::BusyBlind,
            Self::BusyOffline,
            Self::BusyRestore,
            Self::BusyUser,
            Self::Closed,
            Self::Invalid,
        ]
        .get(code as usize)
        .copied()
    }
}

#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
pub struct Ack {
    pub request_id: String,
    pub code: Code,
    pub seq: u64,
}

pub(super) fn expired(plan: &Plan, now: &Now) -> bool {
    let (epoch, clock) = (now.enabled_since, now.clock);
    epoch != Some(plan.enabled_since)
        || clock.wall_ms < plan.accepted_wall_ms
        || clock.mono_ms < plan.accepted_mono_ms
        || now.deadline_wall_ms.max(clock.wall_ms) >= plan.expires_wall_ms
        || clock.mono_ms >= plan.expires_mono_ms
}

pub(super) fn blocked(now: &Now) -> Option<Code> {
    let c = now.conditions;
    if !c.enabled {
        return Some(Code::Off);
    }
    if now.editor_generation.is_none() || now.visible_page.is_none() {
        // BLIND deliberately retires the reverse window and conceals its view.
        // This hold is not a closed editor and conveys no hidden view or ownership.
        return Some(if c.blind {
            Code::BusyBlind
        } else {
            Code::Closed
        });
    }
    if c.record {
        return Some(Code::BusyRecord);
    }
    if c.blind {
        return Some(Code::BusyBlind);
    }
    if c.listen {
        return Some(Code::BusyListen);
    }
    if c.offline {
        return Some(Code::BusyOffline);
    }
    if c.restoring {
        return Some(Code::BusyRestore);
    }
    if now
        .user_touch_mono_ms
        .is_some_and(|last| now.clock.mono_ms < last || now.clock.mono_ms - last < HANDS)
    {
        return Some(Code::BusyUser);
    }
    None
}

pub(super) fn evaluate(request: &Envelope, now: &Now, registry: Registry<'_>) -> Decision {
    let reject = Decision::Decline;
    if !request.target.valid()
        || request.issuer.product != "kirin-os"
        || !identifier(&request.issuer.device)
        || !identifier(&request.issuer.epoch)
        || !(1..=TTL).contains(&request.ttl_ms)
        || (request.issued_at_ms > now.clock.wall_ms
            && request.issued_at_ms > now.resume_after_wall_ms)
    {
        return reject(Code::Invalid);
    }
    if request.target != now.target {
        return reject(Code::NotTarget);
    }
    if !now.conditions.enabled {
        return reject(Code::Off);
    }
    let Some(enabled_since) = now.enabled_since else {
        return reject(Code::Expired);
    };
    // A timestamp in the same millisecond cannot prove newer opt-in/clock continuity.
    if request.issued_at_ms <= enabled_since.wall_ms.max(now.resume_after_wall_ms)
        || now.clock.mono_ms < enabled_since.mono_ms
    {
        return reject(Code::Expired);
    }
    let Some(expires) = request.issued_at_ms.checked_add(request.ttl_ms) else {
        return reject(Code::Invalid);
    };
    let remaining = expires.saturating_sub(now.deadline_wall_ms.max(now.clock.wall_ms));
    if remaining == 0 {
        return reject(Code::Expired);
    }
    if request.version != 1 {
        return reject(Code::Unsupported);
    }
    let Some((_, decode)) = registry.iter().find(|(kind, _)| *kind == request.kind) else {
        return reject(Code::Unsupported);
    };
    let Some(page) = decode(&request.fields) else {
        return reject(Code::Invalid);
    };
    if let Some(code) = blocked(now) {
        return reject(code);
    }
    let (Some(generation), Some(window_since)) = (now.editor_generation, now.window_since) else {
        return reject(Code::Closed);
    };
    if request.issued_at_ms <= window_since.wall_ms || now.clock.mono_ms < window_since.mono_ms {
        return reject(Code::Closed);
    }
    let Some(expires_mono_ms) = now.clock.mono_ms.checked_add(remaining) else {
        return reject(Code::Invalid);
    };
    Decision::Apply(Plan {
        id: request.request_id.clone(),
        target: request.target.clone(),
        generation,
        page,
        enabled_since,
        expires_wall_ms: expires,
        accepted_wall_ms: now.clock.wall_ms,
        expires_mono_ms,
        accepted_mono_ms: now.clock.mono_ms,
    })
}

#[cfg(test)]
#[path = "request_epoch_tests.rs"]
mod epoch_tests;
