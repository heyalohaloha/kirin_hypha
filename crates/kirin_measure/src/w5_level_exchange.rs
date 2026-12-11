//! Optional W5 LEVEL exchange beside, never within, the legacy TIME history.
//! All IO stays on the already-owned PRE/POST endpoint worker.
use super::{
    w5_level_reader::{self, W5LevelDelta, W5LevelPoint},
    *,
};
use crate::meter_session::{TimeRawPoint, TimeWirePoint};
use crate::watch_playback_pass::w5::{meter_window::W5MeasuredPoint, W5Binding};
use std::io::Read;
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
    last: Option<(PathBuf, Envelope)>,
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
        let Some(envelope) = envelope else { return };
        let path = dir.join(FILE);
        match fs::symlink_metadata(&path) {
            Ok(metadata) if !metadata.is_file() => return,
            Ok(_)
                if self
                    .last
                    .as_ref()
                    .is_some_and(|(old_path, old)| *old_path == path && *old == envelope) =>
            {
                return
            }
            Err(error) if error.kind() != std::io::ErrorKind::NotFound => return,
            _ => {}
        }
        let Ok(bytes) = serde_json::to_vec(&envelope) else {
            return;
        };
        if bytes.len() as u64 <= MAX_EXCHANGE_BYTES
            && crate::atomic_file::write_bytes_atomic_metadata(&path, &bytes).is_ok()
        {
            self.last = Some((path, envelope));
        }
    }
}

pub(super) fn read(target: &MeterHistoryTarget, identity: &wire::PreIdentity) -> Option<Envelope> {
    target.post_binding.as_ref()?;
    let path = target.instance_dir.join(FILE);
    if !fs::symlink_metadata(&path).ok()?.is_file() {
        return None;
    }
    let mut options = fs::OpenOptions::new();
    options.read(true);
    #[cfg(unix)]
    {
        use std::os::unix::fs::OpenOptionsExt;
        options.custom_flags(libc::O_NOFOLLOW | libc::O_NONBLOCK);
    }
    #[cfg(windows)]
    {
        use std::os::windows::fs::OpenOptionsExt;
        use windows_sys::Win32::Storage::FileSystem::FILE_FLAG_OPEN_REPARSE_POINT;
        options.custom_flags(FILE_FLAG_OPEN_REPARSE_POINT);
    }
    let file = options.open(&path).ok()?;
    let metadata = file.metadata().ok()?;
    #[cfg(windows)]
    {
        use std::os::windows::fs::MetadataExt;
        use windows_sys::Win32::Storage::FileSystem::FILE_ATTRIBUTE_REPARSE_POINT;
        if metadata.file_attributes() & FILE_ATTRIBUTE_REPARSE_POINT != 0 {
            return None;
        }
    }
    if !metadata.is_file() || metadata.len() > MAX_EXCHANGE_BYTES {
        return None;
    }
    let mut bytes = Vec::new();
    file.take(MAX_EXCHANGE_BYTES + 1)
        .read_to_end(&mut bytes)
        .ok()?;
    if bytes.len() as u64 > MAX_EXCHANGE_BYTES {
        return None;
    }
    let envelope: Envelope = serde_json::from_slice(&bytes).ok()?;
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
