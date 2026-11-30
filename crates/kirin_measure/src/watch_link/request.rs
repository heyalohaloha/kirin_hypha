//! Pure request policy; filesystem and editor adapters remain separate.
use serde::{Deserialize, Serialize};
use serde_json::Value;
use std::collections::VecDeque;
use uuid::Uuid;

#[path = "request_ack_window.rs"]
mod ack_window;
use ack_window::AckWindow;
#[path = "request_decision.rs"]
mod decision;
use decision::{blocked, evaluate, expired};
pub use decision::{Ack, Code};

pub const MAX_BYTES: usize = 4096;
const TTL: u64 = 3000;
const HANDS: u64 = 1000;
const RECENT: usize = 32;

#[derive(Clone, Debug, Deserialize, PartialEq, Eq)]
pub struct Target {
    pub instance_id: String,
    pub daw_session_id: String,
    pub host_process_id: u32,
    pub watch_owner_id: String,
}
fn identifier(s: &str) -> bool {
    !s.is_empty()
        && s.len() <= 80
        && s.bytes()
            .all(|b| b.is_ascii_alphanumeric() || b == b'-' || b == b'_')
}
fn uuid(s: &str) -> bool {
    Uuid::parse_str(s).is_ok_and(|id| !id.is_nil() && id.hyphenated().to_string() == s)
}
impl Target {
    pub(super) fn valid(&self) -> bool {
        identifier(&self.instance_id)
            && (self.daw_session_id.is_empty() || identifier(&self.daw_session_id))
            && self.host_process_id != 0
            && uuid(&self.watch_owner_id)
    }
}
#[derive(Clone, Debug, Deserialize)]
struct RequestIdProbe {
    request_id: String,
}
#[derive(Clone, Debug, Deserialize)]
struct Issuer {
    product: String,
    device: String,
    epoch: String,
}
#[derive(Clone, Debug, Deserialize)]
struct Envelope {
    version: u32,
    request_id: String,
    kind: String,
    target: Target,
    issuer: Issuer,
    issued_at_ms: u64,
    ttl_ms: u64,
    #[serde(flatten)]
    fields: serde_json::Map<String, Value>,
}
#[derive(Clone, Debug, Deserialize, PartialEq, Eq)]
pub struct Page {
    pub domain: String,
    pub page: String,
    pub target: String,
    pub time_range: Option<String>,
}
pub type KindDecoder = fn(&serde_json::Map<String, Value>) -> Option<Page>;
pub type Registry<'a> = &'a [(&'a str, KindDecoder)];

#[derive(Clone, Copy, Debug, Default)]
pub struct Conditions {
    pub enabled: bool,
    pub keep: bool,
    pub record: bool,
    pub listen: bool,
    pub blind: bool,
    pub offline: bool,
    pub restoring: bool,
}
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Clock {
    pub wall_ms: u64,
    pub mono_ms: u64,
}
#[derive(Clone, Debug)]
pub struct Now {
    pub target: Target,
    pub editor_generation: Option<u64>,
    pub window_since: Option<Clock>,
    pub visible_page: Option<Page>,
    pub visible_page_seq: Option<u64>,
    pub user_touch_mono_ms: Option<u64>,
    pub conditions: Conditions,
    pub clock: Clock,
    pub deadline_wall_ms: u64,
    pub resume_after_wall_ms: u64,
    pub enabled_since: Option<Clock>,
}
impl Now {
    pub fn permits_read(&self) -> bool {
        self.conditions.enabled && self.target.valid()
    }
}

// Construct only at the (unimplemented) same-handle proof boundary, never from request JSON.
// Fields are private: ingress adapter must be reviewed as part of this module, not an IPC flag.
pub struct VerifiedBytes<'a>(&'a [u8]);
impl<'a> VerifiedBytes<'a> {
    pub(super) fn from_owned_file(bytes: &'a super::owned_file::OwnedRequest) -> Self {
        Self(bytes.as_bytes())
    }
}

#[derive(Clone, Debug)]
pub struct Plan {
    id: String,
    target: Target,
    generation: u64,
    page: Page,
    enabled_since: Clock,
    expires_wall_ms: u64,
    accepted_wall_ms: u64,
    expires_mono_ms: u64,
    accepted_mono_ms: u64,
}
impl Plan {
    pub fn page(&self) -> &Page {
        &self.page
    }
    pub fn request_id(&self) -> &str {
        &self.id
    }
}

// Keep the admitted plan inline; the other decisions do not own a plan.
#[allow(clippy::large_enum_variant)]
#[derive(Clone, Debug)]
pub enum Decision {
    Silent,
    Decline(Code),
    Apply(Plan),
}
#[derive(Clone, Debug)]
pub struct Observation {
    // Read the actual production page before and after the real UI action on its message thread.
    pub target: Target,
    pub editor_generation: u64,
    pub old: Page,
    pub new: Page,
}

#[derive(Clone, Debug)]
struct Seen {
    id: String,
    receipt: Option<Code>,
    duplicate_ack: bool,
}
#[derive(Default)]
pub struct State {
    // One instance's current Watch owner lifetime. Pending/UI receipts cannot cross identity changes.
    target: Option<Target>,
    recent: VecDeque<Seen>,
    acks: AckWindow,
    pending: Option<Plan>,
    last_ack_seq: u64,
    acting: Option<Plan>,
    last_seen_id: Option<String>,
}
impl State {
    fn bind(&mut self, target: &Target) {
        if self.target.as_ref() != Some(target) {
            self.target = Some(target.clone());
            self.recent.clear();
            self.acks = AckWindow::default();
            self.pending = None;
            self.acting = None;
            self.last_ack_seq = 0;
            self.last_seen_id = None;
        }
    }
    fn remember(&mut self, id: &str) {
        self.recent.push_back(Seen {
            id: id.to_owned(),
            receipt: None,
            duplicate_ack: false,
        });
        if self.recent.len() > RECENT {
            self.recent.pop_front();
        }
    }
    fn append_ack(&mut self, id: &str, code: Code, seq: u64) {
        self.acks.push(Ack {
            request_id: id.to_owned(),
            code,
            seq,
        });
    }
    pub(super) fn retain_applied_for(&mut self, origin: Option<[u8; 36]>) {
        self.acks.set_origin(origin);
    }
    fn emit(&mut self, id: &str, code: Code, watch_seq: u64) {
        let Some(seen) = self.recent.iter_mut().find(|item| item.id == id) else {
            return;
        };
        if seen.receipt.is_some() || watch_seq == 0 || watch_seq <= self.last_ack_seq {
            return;
        }
        seen.receipt = Some(code);
        self.last_ack_seq = watch_seq;
        self.append_ack(id, code, watch_seq);
    }
    fn already_current(&mut self, id: &str, now: &Now) {
        let Some(seq) = now.visible_page_seq.filter(|seq| *seq != 0) else {
            return;
        };
        let Some(seen) = self.recent.iter_mut().find(|item| item.id == id) else {
            return;
        };
        if seen.receipt.is_some() {
            return;
        }
        // The ACK reports the existing page's sequence, not a newly produced view.
        seen.receipt = Some(Code::Applied);
        self.append_ack(id, Code::Applied, seq);
    }
    fn replay(&mut self, id: &str, watch_seq: u64) -> Option<Decision> {
        if self.last_seen_id.as_deref() == Some(id) {
            return Some(Decision::Silent);
        }
        let seen = self.recent.iter_mut().find(|item| item.id == id)?;
        self.last_seen_id = Some(id.to_owned());
        if seen.duplicate_ack
            || self.acks.iter().any(|ack| ack.request_id == id)
            || watch_seq == 0
            || watch_seq <= self.last_ack_seq
            || self.pending.as_ref().is_some_and(|plan| plan.id == id)
            || self.acting.as_ref().is_some_and(|plan| plan.id == id)
        {
            return Some(Decision::Silent);
        }
        seen.duplicate_ack = true;
        self.last_ack_seq = watch_seq;
        self.append_ack(id, Code::Duplicate, watch_seq);
        Some(Decision::Decline(Code::Duplicate))
    }
    pub(super) fn bind_owner(&mut self, target: &Target) {
        self.bind(target);
    }

    pub(super) fn latest_publication_seq(&self) -> u64 {
        self.last_ack_seq
    }

    pub(super) fn reject_action(&mut self, action: Action, code: Code, watch_seq: u64) -> bool {
        if code == Code::Applied
            || self.acting.as_ref().is_none_or(|plan| {
                plan.id != action.plan.id
                    || plan.target != action.plan.target
                    || plan.generation != action.plan.generation
            })
        {
            return false;
        }
        self.acting = None;
        self.emit(&action.plan.id, code, watch_seq);
        true
    }

    pub(super) fn confirm_current(&mut self, action: Action, now: &Now) -> bool {
        let active = self.acting.as_ref().is_some_and(|p| {
            p.id == action.plan.id
                && p.generation == action.plan.generation
                && p.target == action.plan.target
        });
        if !active
            || !now.permits_read()
            || expired(&action.plan, now)
            || now.editor_generation != Some(action.plan.generation)
            || now.target != action.plan.target
            || blocked(now).is_some()
            || now.visible_page.as_ref() != Some(&action.plan.page)
            || now.visible_page_seq.is_none_or(|v| v == 0)
        {
            return false;
        }
        self.acting = None;
        self.already_current(&action.plan.id, now);
        true
    }

    pub(super) fn discard_editor(&mut self) {
        self.pending = None;
        self.acting = None;
    }

    pub fn acks(&self) -> impl Iterator<Item = &Ack> {
        self.acks.iter()
    }

    pub fn receive(
        &mut self,
        now: &Now,
        record: Option<VerifiedBytes<'_>>,
        registry: Registry<'_>,
        watch_seq: u64,
    ) -> Decision {
        // OFF must gate before any adapter call, too; this guard prevents an in-flight result
        // from being decoded after the setting was turned off.
        if !now.permits_read() {
            self.pending = None;
            self.acting = None;
            return Decision::Silent;
        }
        self.bind(&now.target);
        if self
            .acting
            .as_ref()
            .is_some_and(|active| expired(active, now))
        {
            self.acting = None;
        }
        if self
            .pending
            .as_ref()
            .is_some_and(|active| expired(active, now))
        {
            if let Some(expired_plan) = self.pending.take() {
                self.emit(&expired_plan.id, Code::Expired, watch_seq);
            }
        }
        let Some(VerifiedBytes(bytes)) = record else {
            return Decision::Silent;
        };
        if bytes.len() > MAX_BYTES {
            return Decision::Silent;
        }
        // Derived typed deserialization also rejects duplicate known keys. Without a trusted
        // unambiguous ID do not manufacture an ACK using a lossy fallback parse.
        let request = match serde_json::from_slice::<Envelope>(bytes) {
            Ok(value) => value,
            Err(_) => {
                let Ok(probe) = serde_json::from_slice::<RequestIdProbe>(bytes) else {
                    return Decision::Silent;
                };
                if !uuid(&probe.request_id) {
                    return Decision::Silent;
                }
                if let Some(replay) = self.replay(&probe.request_id, watch_seq) {
                    return replay;
                }
                if self.pending.is_some() || self.acting.is_some() {
                    return Decision::Silent;
                }
                self.last_seen_id = Some(probe.request_id.clone());
                self.remember(&probe.request_id);
                self.emit(&probe.request_id, Code::Invalid, watch_seq);
                return Decision::Decline(Code::Invalid);
            }
        };
        if !uuid(&request.request_id) {
            return Decision::Silent;
        }
        if let Some(replay) = self.replay(&request.request_id, watch_seq) {
            return replay;
        }
        if self.pending.is_some() || self.acting.is_some() {
            return Decision::Silent;
        } // one queued intent, no replacement
        self.last_seen_id = Some(request.request_id.clone());
        self.remember(&request.request_id);
        let decision = evaluate(&request, now, registry);
        match &decision {
            Decision::Decline(code) => self.emit(&request.request_id, *code, watch_seq),
            Decision::Apply(plan) => self.pending = Some(plan.clone()),
            Decision::Silent => {}
        }
        decision
    }

    // Call on message thread immediately before the product's existing explicit page setter.
    // Same tick receipt is not proof that the target is still writable.
    fn before_action(&mut self, request_id: &str, now: &Now, watch_seq: u64) -> Decision {
        if !now.permits_read() {
            self.pending = None;
            self.acting = None;
            return Decision::Silent;
        }
        self.bind(&now.target);
        let Some(plan) = self
            .pending
            .as_ref()
            .filter(|plan| plan.id == request_id)
            .cloned()
        else {
            return Decision::Silent;
        };
        let code = if expired(&plan, now) {
            Some(Code::Expired)
        } else if now.editor_generation != Some(plan.generation) {
            Some(Code::Closed)
        } else {
            blocked(now)
        };
        if let Some(code) = code {
            self.pending = None;
            self.emit(request_id, code, watch_seq);
            return Decision::Decline(code);
        }
        // Even a no-op needs the current editor guards before confirming
        // the existing view. The ordinary take/confirm path supplies those.
        Decision::Apply(plan)
    }

    // A caller must never call a GUI action twice for a successful before_action decision.
    // Consume this plan before invoking the native setter; only a single Action can be finished.
    pub fn take_action(&mut self, request_id: &str, now: &Now, watch_seq: u64) -> Option<Action> {
        let Decision::Apply(_) = self.before_action(request_id, now, watch_seq) else {
            return None;
        };
        let plan = self.pending.take()?;
        let before = now.visible_page.clone()?;
        self.acting = Some(plan.clone());
        Some(Action { plan, before })
    }

    pub fn finish(
        &mut self,
        action: Action,
        now: &Now,
        observed: Option<Observation>,
        watch_seq: u64,
    ) -> Option<String> {
        let Action { plan, before } = action;
        if self.acting.as_ref().is_none_or(|active| {
            active.id != plan.id
                || active.target != plan.target
                || active.generation != plan.generation
        }) {
            return None;
        }
        self.acting = None;
        if !now.permits_read()
            || now.target != plan.target
            || self.target.as_ref() != Some(&plan.target)
            || now.editor_generation != Some(plan.generation)
            || expired(&plan, now)
        {
            return None;
        }
        let seen = observed?;
        if seen.target != plan.target
            || seen.editor_generation != plan.generation
            || seen.old != before
            || seen.old == seen.new
            || seen.new != plan.page
            || now.visible_page.as_ref() != Some(&seen.new)
        {
            return None;
        }
        if watch_seq == 0
            || watch_seq <= self.last_ack_seq
            || !self
                .recent
                .iter()
                .any(|entry| entry.id == plan.id && entry.receipt.is_none())
        {
            return None;
        }
        self.retain_applied_for(plan.id.as_bytes().try_into().ok());
        self.emit(&plan.id, Code::Applied, watch_seq);
        Some(format!("request:{}", plan.id))
    }
}
pub struct Action {
    plan: Plan,
    before: Page,
}
impl Action {
    pub fn page(&self) -> &Page {
        &self.plan.page
    }
}

#[cfg(test)]
#[path = "same_view_ack_fixture.rs"]
pub(super) mod same_view_ack_fixture;

#[cfg(test)]
#[path = "request_contract_fixture/request_candidate_tests.rs"]
mod tests;
