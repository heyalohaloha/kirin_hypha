//! Inert proposal: no I/O, system clock, threads, GUI, or publisher.
use serde::{Deserialize, Serialize};
use serde_json::Value;
use std::collections::VecDeque;
use uuid::Uuid;

pub const MAX_BYTES: usize = 4096;
const TTL: u64 = 3000;
const HANDS: u64 = 1000;
const RECENT: usize = 32;
const ACKS: usize = 4;

#[derive(Clone, Debug, Deserialize, PartialEq, Eq)]
pub struct Target {
    pub instance_id: String,
    pub daw_session_id: String,
    pub host_process_id: u32,
    pub watch_owner_id: String,
}
fn identifier(s: &str) -> bool {
    !s.is_empty() && s.len() <= 80 && s.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'-' || b == b'_')
}
fn uuid(s: &str) -> bool {
    Uuid::parse_str(s).is_ok_and(|id| !id.is_nil() && id.hyphenated().to_string() == s)
}
impl Target {
    fn valid(&self) -> bool {
        identifier(&self.instance_id) && identifier(&self.daw_session_id)
            && self.host_process_id != 0 && uuid(&self.watch_owner_id)
    }
}
#[derive(Clone, Debug, Deserialize)]
struct RequestIdProbe { request_id: String }
#[derive(Clone, Debug, Deserialize)]
struct Issuer { product: String, device: String, epoch: String }
#[derive(Clone, Debug, Deserialize)]
struct Envelope {
    version: u32, request_id: String, kind: String, target: Target, issuer: Issuer,
    issued_at_ms: u64, ttl_ms: u64,
    #[serde(flatten)] fields: serde_json::Map<String, Value>,
}
#[derive(Clone, Debug, Deserialize, PartialEq, Eq)]
pub struct Page {
    pub domain: String, pub page: String, pub target: String, pub time_range: Option<String>,
}
pub type KindDecoder = fn(&serde_json::Map<String, Value>) -> Option<Page>;
pub type Registry<'a> = &'a [(&'a str, KindDecoder)];

#[derive(Clone, Copy, Debug, Serialize, PartialEq, Eq)]
#[serde(rename_all = "snake_case")]
pub enum Code {
    Applied, NotTarget, Expired, Duplicate, Unsupported, Off, BusyKeep, BusyListen,
    BusyBlind, BusyOffline, BusyRestore, BusyUser, Closed, Invalid,
}
#[derive(Clone, Debug, Serialize, PartialEq, Eq)]
pub struct Ack { pub request_id: String, pub code: Code, pub seq: u64 }

#[derive(Clone, Copy, Debug, Default)]
pub struct Conditions {
    pub enabled: bool, pub keep: bool, pub record: bool, pub listen: bool, pub blind: bool,
    pub offline: bool, pub restoring: bool,
}
#[derive(Clone, Copy, Debug)]
pub struct Clock { pub wall_ms: u64, pub mono_ms: u64 }
#[derive(Clone, Debug)]
pub struct Now {
    pub target: Target, pub editor_generation: Option<u64>, pub visible_page: Option<Page>,
    pub visible_page_seq: Option<u64>,
    pub user_touch_mono_ms: Option<u64>, pub conditions: Conditions, pub clock: Clock,
}
impl Now {
    pub fn permits_read(&self) -> bool { self.conditions.enabled && self.target.valid() }
}

// Construct only at the (unimplemented) same-handle proof boundary, never from request JSON.
// Fields are private: ingress adapter must be reviewed as part of this module, not an IPC flag.
pub struct VerifiedBytes<'a>(&'a [u8]);

#[derive(Clone, Debug)]
pub struct Plan { id: String, target: Target, generation: u64, page: Page,
    expires_wall_ms: u64, accepted_wall_ms: u64, expires_mono_ms: u64, accepted_mono_ms: u64 }
impl Plan {
    pub fn page(&self) -> &Page { &self.page }
    pub fn request_id(&self) -> &str { &self.id }
}

#[derive(Clone, Debug)]
pub enum Decision {
    Silent, AlreadyCurrent, Decline(Code), Apply(Plan),
}
#[derive(Clone, Debug)]
pub struct Observation {
    // Read the actual production page before and after the real UI action on its message thread.
    pub target: Target, pub editor_generation: u64, pub old: Page, pub new: Page,
}

#[derive(Clone, Debug)]
struct Seen { id: String, receipt: Option<Code>, duplicate_ack: bool }
#[derive(Default)]
pub struct State {
    // One instance's current Watch owner lifetime. Pending/UI receipts cannot cross identity changes.
    target: Option<Target>, recent: VecDeque<Seen>, acks: VecDeque<Ack>, pending: Option<Plan>,
    last_ack_seq: u64, acting: Option<Plan>, last_seen_id: Option<String>,
}
impl State {
    fn bind(&mut self, target: &Target) {
        if self.target.as_ref() != Some(target) {
            self.target = Some(target.clone()); self.recent.clear(); self.acks.clear();
            self.pending = None; self.acting = None; self.last_ack_seq = 0; self.last_seen_id = None;
        }
    }
    fn remember(&mut self, id: &str) {
        self.recent.push_back(Seen { id: id.to_owned(), receipt: None, duplicate_ack: false });
        if self.recent.len() > RECENT { self.recent.pop_front(); }
    }
    fn append_ack(&mut self, id: &str, code: Code, seq: u64) {
        self.acks.push_back(Ack { request_id: id.to_owned(), code, seq });
        if self.acks.len() > ACKS { self.acks.pop_front(); }
    }
    fn emit(&mut self, id: &str, code: Code, watch_seq: u64) {
        let Some(seen) = self.recent.iter_mut().find(|item| item.id == id) else { return; };
        if seen.receipt.is_some() || watch_seq == 0 || watch_seq <= self.last_ack_seq { return; }
        seen.receipt = Some(code);
        self.last_ack_seq = watch_seq;
        self.append_ack(id, code, watch_seq);
    }
    fn already_current(&mut self, id: &str, now: &Now) {
        let Some(seq) = now.visible_page_seq.filter(|seq| *seq != 0) else { return; };
        let Some(seen) = self.recent.iter_mut().find(|item| item.id == id) else { return; };
        if seen.receipt.is_some() { return; }
        // The ACK reports the existing page's sequence, not a newly produced view.
        seen.receipt = Some(Code::Applied);
        self.append_ack(id, Code::Applied, seq);
    }
    fn replay(&mut self, id: &str, watch_seq: u64) -> Option<Decision> {
        if self.last_seen_id.as_deref() == Some(id) { return Some(Decision::Silent); }
        let seen = self.recent.iter_mut().find(|item| item.id == id)?;
        self.last_seen_id = Some(id.to_owned());
        if seen.duplicate_ack || self.acks.iter().any(|ack| ack.request_id == id)
            || watch_seq == 0 || watch_seq <= self.last_ack_seq
            || self.pending.as_ref().is_some_and(|plan| plan.id == id)
            || self.acting.as_ref().is_some_and(|plan| plan.id == id) {
            return Some(Decision::Silent);
        }
        seen.duplicate_ack = true;
        self.last_ack_seq = watch_seq;
        self.append_ack(id, Code::Duplicate, watch_seq);
        Some(Decision::Decline(Code::Duplicate))
    }
    pub fn acks(&self) -> impl Iterator<Item=&Ack> { self.acks.iter() }

    pub fn receive(&mut self, now: &Now, record: Option<VerifiedBytes<'_>>, registry: Registry<'_>, watch_seq: u64) -> Decision {
        // OFF must gate before any adapter call, too; this guard prevents an in-flight result
        // from being decoded after the setting was turned off.
        if !now.permits_read() { self.pending=None; self.acting=None; return Decision::Silent; }
        self.bind(&now.target);
        let Some(VerifiedBytes(bytes)) = record else { return Decision::Silent; };
        if bytes.len() > MAX_BYTES { return Decision::Silent; }
        // Derived typed deserialization also rejects duplicate known keys. Without a trusted
        // unambiguous ID do not manufacture an ACK using a lossy fallback parse.
        if self.acting.as_ref().is_some_and(|active| expired(active,now.clock)) { self.acting=None; }
        if self.pending.as_ref().is_some_and(|active| expired(active,now.clock)) {
            if let Some(expired_plan)=self.pending.take() { self.emit(&expired_plan.id,Code::Expired,watch_seq); }
        }
        let request = match serde_json::from_slice::<Envelope>(bytes) {
            Ok(value) => value,
            Err(_) => {
                let Ok(probe)=serde_json::from_slice::<RequestIdProbe>(bytes) else { return Decision::Silent; };
                if !uuid(&probe.request_id) { return Decision::Silent; }
                if let Some(replay) = self.replay(&probe.request_id, watch_seq) { return replay; }
                if self.pending.is_some() || self.acting.is_some() { return Decision::Silent; }
                self.last_seen_id = Some(probe.request_id.clone());
                self.remember(&probe.request_id);self.emit(&probe.request_id,Code::Invalid,watch_seq);
                return Decision::Decline(Code::Invalid);
            }
        };
        if !uuid(&request.request_id) { return Decision::Silent; }
        if let Some(replay) = self.replay(&request.request_id, watch_seq) { return replay; }
        if self.pending.is_some() || self.acting.is_some() { return Decision::Silent; } // one queued intent, no replacement
        self.last_seen_id = Some(request.request_id.clone());
        self.remember(&request.request_id);
        let decision = evaluate(&request, now, registry);
        match &decision {
            Decision::Decline(code) => self.emit(&request.request_id, *code, watch_seq),
            Decision::Apply(plan) => self.pending=Some(plan.clone()),
            Decision::AlreadyCurrent => self.already_current(&request.request_id, now),
            Decision::Silent => {}
        }
        decision
    }

    // Call on message thread immediately before the product's existing explicit page setter.
    // Same tick receipt is not proof that the target is still writable.
    fn before_action(&mut self, request_id: &str, now: &Now, watch_seq: u64) -> Decision {
        if !now.permits_read() { self.pending=None; self.acting=None; return Decision::Silent; }
        self.bind(&now.target);
        let Some(plan)=self.pending.as_ref().filter(|plan|plan.id==request_id).cloned() else { return Decision::Silent; };
        let code=if expired(&plan,now.clock) { Some(Code::Expired) }
            else if now.editor_generation != Some(plan.generation) { Some(Code::Closed) }
            else { blocked(now) };
        if let Some(code)=code {
            self.pending=None; self.emit(request_id,code,watch_seq); return Decision::Decline(code);
        }
        if now.visible_page.as_ref()==Some(&plan.page) {
            self.pending=None; self.already_current(request_id, now); return Decision::AlreadyCurrent;
        }
        Decision::Apply(plan)
    }

    // A caller must never call a GUI action twice for a successful before_action decision.
    // Consume this plan before invoking the native setter; only a single Action can be finished.
    pub fn take_action(&mut self, request_id: &str, now: &Now, watch_seq: u64) -> Option<Action> {
        let Decision::Apply(_) = self.before_action(request_id,now,watch_seq) else { return None; };
        let plan = self.pending.take()?;
        let before = now.visible_page.clone()?;
        self.acting=Some(plan.clone());
        Some(Action {plan,before})
    }

    pub fn finish(&mut self, action: Action, now: &Now, observed: Option<Observation>,
                  watch_seq: u64) -> Option<String> {
        let Action {plan,before}=action;
        if self.acting.as_ref().is_none_or(|active|active.id!=plan.id || active.target!=plan.target || active.generation!=plan.generation) { return None; }
        self.acting=None;
        if !now.permits_read() || now.target!=plan.target || self.target.as_ref()!=Some(&plan.target)
            || now.editor_generation!=Some(plan.generation) || expired(&plan,now.clock) { return None; }
        let seen=observed?;
        if seen.target!=plan.target || seen.editor_generation!=plan.generation
            || seen.old!=before || seen.old==seen.new || seen.new!=plan.page || now.visible_page.as_ref()!=Some(&seen.new) {
            return None;
        }
        if watch_seq==0 || watch_seq<=self.last_ack_seq || !self.recent.iter().any(|entry|entry.id==plan.id&&entry.receipt.is_none()) {
            return None;
        }
        self.emit(&plan.id,Code::Applied,watch_seq);
        Some(format!("request:{}",plan.id))
    }
}
pub struct Action { plan: Plan, before: Page }
impl Action {
    pub fn page(&self) -> &Page { &self.plan.page }
    pub fn request_id(&self) -> &str { &self.plan.id }
}
fn expired(plan:&Plan, now:Clock) -> bool {
    now.wall_ms<plan.accepted_wall_ms || now.mono_ms<plan.accepted_mono_ms
        || now.wall_ms>=plan.expires_wall_ms || now.mono_ms>=plan.expires_mono_ms
}
fn blocked(now:&Now) -> Option<Code> {
    let c=now.conditions;
    if !c.enabled { return Some(Code::Off); }
    if now.editor_generation.is_none() || now.visible_page.is_none() { return Some(Code::Closed); }
    if c.keep || c.record { return Some(Code::BusyKeep); }
    if c.blind { return Some(Code::BusyBlind); }
    if c.listen { return Some(Code::BusyListen); }
    if c.offline { return Some(Code::BusyOffline); }
    if c.restoring { return Some(Code::BusyRestore); }
    if now.user_touch_mono_ms.is_some_and(|last| now.clock.mono_ms<last || now.clock.mono_ms-last<HANDS) {
        return Some(Code::BusyUser);
    }
    None
}
fn evaluate(request:&Envelope, now:&Now, registry:Registry<'_>) -> Decision {
    let reject=Decision::Decline;
    if !request.target.valid() || request.issuer.product!="kirin-os"
        || !identifier(&request.issuer.device) || !identifier(&request.issuer.epoch)
        || !(1..=TTL).contains(&request.ttl_ms) || request.issued_at_ms>now.clock.wall_ms {
        return reject(Code::Invalid);
    }
    if request.target!=now.target { return reject(Code::NotTarget); }
    let Some(expires)=request.issued_at_ms.checked_add(request.ttl_ms) else { return reject(Code::Invalid); };
    let remaining=expires.saturating_sub(now.clock.wall_ms);
    if remaining==0 { return reject(Code::Expired); }
    if request.version!=1 { return reject(Code::Unsupported); }
    let Some((_,decode))=registry.iter().find(|(kind,_)| *kind==request.kind) else { return reject(Code::Unsupported); };
    let Some(page)=decode(&request.fields) else { return reject(Code::Invalid); };
    if let Some(code)=blocked(now) { return reject(code); }
    if now.visible_page.as_ref()==Some(&page) { return Decision::AlreadyCurrent; }
    let Some(generation)=now.editor_generation else { return reject(Code::Closed); };
    let Some(expires_mono_ms)=now.clock.mono_ms.checked_add(remaining) else { return reject(Code::Invalid); };
    Decision::Apply(Plan {id:request.request_id.clone(),target:request.target.clone(),generation,page,
        expires_wall_ms:expires,accepted_wall_ms:now.clock.wall_ms,
        expires_mono_ms,accepted_mono_ms:now.clock.mono_ms})
}

#[cfg(test)]
#[path = "request_candidate_tests.rs"]
mod tests;

