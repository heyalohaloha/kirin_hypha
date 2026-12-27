//! Optional W5 LEVEL exchange beside, never within, the legacy TIME history.
//! All IO stays on the already-owned PRE/POST endpoint worker.
use super::publisher::FileStamp;
use super::{
    w5_level_reader::{self, W5LevelDelta, W5LevelPoint},
    *,
};
use crate::meter_session::{TimeRawPoint, TimeWirePoint};
use crate::watch_playback_pass::w5::{meter_window::W5MeasuredPoint, W5Binding};
use crate::watch_snapshot_lease::watch_bus::peer::{Kind, Relay};
use std::time::Instant;

const FILE: &str = "w5_level_history.json";
const SCHEMA: u8 = 1;

#[derive(Clone, Debug, Deserialize, PartialEq, Serialize)]
#[serde(deny_unknown_fields)]
pub(super) struct Envelope {
    schema: u8,
    pre_instance: String,
    watch_owner: String,
    daw_session: String,
    points: Vec<W5LevelPoint>,
}

#[derive(Default)]
pub(super) struct Writer {
    /// Without a stamp the POST has it from the open slot, and the file follows.
    last: Option<(PathBuf, Envelope, Option<FileStamp>)>,
    relay: Relay,
}

impl Writer {
    pub(super) fn stage(
        &self,
        session: &MeterSession,
        pre: &str,
        daw: &str,
        owner: &str,
    ) -> Option<Envelope> {
        let points = session.w5_pre_measurements();
        if pre.is_empty() || owner.is_empty() || (points.is_empty() && self.last.is_none()) {
            return None;
        }
        Some(Envelope {
            schema: SCHEMA,
            pre_instance: pre.into(),
            watch_owner: owner.into(),
            daw_session: daw.into(),
            points,
        })
    }

    pub(super) fn write(&mut self, dir: &Path, envelope: Option<Envelope>) {
        let now = Instant::now();
        self.relay.settle(now);
        let Some(envelope) = envelope else { return };
        let path = dir.join(FILE);
        if self.last.as_ref().is_some_and(|(old_path, old, stamp)| {
            stamp.is_none() && *old_path == path && *old == envelope
        }) {
            return;
        }
        // The file is looked at only where it carries the value: what the open slot takes needs no
        // look at all (ten looks a second for each PRE).
        let filed = self.last.as_ref().and_then(|(old_path, old, stamp)| {
            (*old_path == path && *old == envelope)
                .then_some(stamp.as_ref())
                .flatten()
        });
        if filed.is_some_and(|stamp| {
            fs::symlink_metadata(&path)
                .is_ok_and(|metadata| FileStamp::from_metadata(&metadata).as_ref() == Some(stamp))
        }) {
            return;
        }
        let Ok(bytes) = serde_json::to_vec(&envelope) else {
            return;
        };
        if bytes.len() as u64 > MAX_EXCHANGE_BYTES {
            return;
        }
        let Err(bytes) = self.relay.send(&path, Kind::Levels, bytes, now) else {
            self.last = Some((path, envelope, None));
            return;
        };
        match fs::symlink_metadata(&path) {
            Ok(metadata) if !metadata.is_file() => return,
            Err(error) if error.kind() != std::io::ErrorKind::NotFound => return,
            _ => {}
        }
        if let Ok(written) = crate::atomic_file::write_bytes_atomic_metadata(&path, &bytes) {
            if let Some(stamp) = FileStamp::confirmed_write(&written, &path) {
                self.last = Some((path, envelope, Some(stamp)));
            }
        }
    }
}

pub(super) fn read(target: &MeterHistoryTarget, identity: &wire::PreIdentity) -> Option<Envelope> {
    target.post_binding.as_ref()?;
    let envelope: Envelope =
        wire::read_handed(&target.instance_dir.join(FILE), Kind::Levels).ok()?;
    (envelope.schema == SCHEMA
        && envelope.pre_instance == identity.instance_id
        && !envelope.watch_owner.is_empty()
        && envelope.watch_owner == identity.watch_owner_id
        && envelope.daw_session == identity.daw_session_id
        && envelope.points.len() <= w5_level_reader::MAX_POINTS)
        .then_some(envelope)
}

pub(super) fn pair(
    peer: Option<&Envelope>,
    pre_latest: Option<&TimeWirePoint>,
    local: Option<&W5MeasuredPoint>,
    post_latest: Option<&TimeRawPoint>,
    target: &MeterHistoryTarget,
    now: Instant,
) -> Option<W5LevelDelta> {
    let local = local?;
    let (binding, ticket) = local
        .1
        .short_400ms
        .or(local.1.long_3s)?
        .start
        .identity
        .selected_post?;
    let provenance = target.post_binding.as_ref()?;
    let (owner_a, owner_b) = uuid::Uuid::parse_str(&provenance.pair_owner_id)
        .ok()?
        .as_u64_pair();
    if binding.binding_revision != provenance.generation
        || binding.claim != provenance.claimed_at_bits
        || binding.post_owner != [owner_a, owner_b]
    {
        return None;
    }
    w5_level_reader::current(
        &peer?.points,
        pre_latest?,
        local,
        post_latest?,
        binding,
        ticket,
        now,
    )
}

impl MeterDeltaHistoryExchange {
    /// Non-RT editor-only. The caller still checks that this is the current native Watch
    /// selection before and after the call. No legacy cache is written.
    pub fn w5_level_delta(
        &self,
        binding: &W5Binding,
        ticket: u64,
        now: Instant,
    ) -> Option<W5LevelDelta> {
        let session = self.meter_session.try_lock().ok()?;
        if !session.time_is_active() {
            return None;
        }
        let latest = session.time_raw_latest()?;
        let delta = self.delta.try_lock().ok()?.w5?;
        (delta.binding == *binding
            && delta.post_ticket == ticket
            && binding.binding_revision == self.time_authority_revision()
            && latest.wire.span == delta.post_span
            && latest.wire.run == delta.post_run
            && latest.wire.observed == delta.post_observed
            && latest.completed == delta.completed
            && !delta.remaining(now).is_zero())
        .then_some(delta)
    }
}

#[cfg(test)]
#[path = "w5_level_exchange_tests.rs"]
mod tests;
