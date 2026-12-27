//! Capture-generation identity shared by one Record operation.
//!
//! A generation is the producer-owned transaction key.  Kirin OS must never
//! reconstruct a Drop set from names, wall-clock windows, or all open sessions.
//! Every project shelf participating in one Record receives the same immutable
//! identity before any Record signal is armed.

use serde::{Deserialize, Serialize};
use std::fs;
use std::io;
use std::path::{Path, PathBuf};
use uuid::Uuid;

pub const CAPTURE_GENERATION_SUBDIR: &str = "capture_generation";
pub const CAPTURE_GENERATION_CURRENT: &str = "current.json";
pub const CAPTURE_GENERATION_PREPARING: &str = "preparing.json";
pub const CAPTURE_GENERATION_SCHEMA: &str = "capture_generation.v1";
pub const CAPTURE_GENERATION_ARCHIVE_SUBDIR: &str = "by_generation";
/// One immutable Record generation is the exact producer roster consumed by Kirin OS.
/// Keep this equal to the installation pairing cap so a successful producer action can never
/// create a roster the consumer must reject wholesale.
pub const MAX_CAPTURE_GENERATION_MEMBERS: usize = crate::capture_contract::MAX_CAPTURE_PAIRS;

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq, PartialOrd, Ord)]
pub struct CaptureGenerationMember {
    pub project_hash: String,
    pub post_instance_id: String,
    #[serde(default)]
    pub pre_instance_id: String,
    /// The exact Record session path for this member. Assigned before the roster is published;
    /// Kirin OS follows it directly instead of scanning historical claim files.
    #[serde(default)]
    pub record_session_id: String,
}

/// Human-facing and semantic metadata for one immutable member.
///
/// `pair_key` is not a second identity: it is the consumer-facing name of the exact
/// `record_session_id`. Keeping the equality explicit prevents two independent IDs from drifting.
/// `channel_key` is the persisted PRE instance id, not a display-name classification. This makes
/// one exact channel unique inside a generation even when names change or collide. `channel_role`
/// is optional semantic metadata; an arbitrary display name is always valid without a role.
#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq, PartialOrd, Ord)]
pub struct CaptureGenerationMemberIdentity {
    pub pair_key: String,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub display_name: Option<String>,
    pub channel_key: String,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub channel_role: Option<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct CaptureGeneration {
    pub schema_version: String,
    pub capture_generation_id: String,
    pub originator_post_instance_id: String,
    pub daw_session_id: String,
    pub host_process_id: u32,
    pub started_at_ms: i64,
    /// Immutable Record roster. Drop is publishable only when every member
    /// produced exactly one closed pair session in this generation.
    pub members: Vec<CaptureGenerationMember>,
    /// Additive v1 metadata. Empty is accepted only for captures produced before this contract.
    /// New captures contain exactly one identity for every member.
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub member_identities: Vec<CaptureGenerationMemberIdentity>,
}

impl CaptureGeneration {
    pub fn new_single(
        project_hash: String,
        originator_post_instance_id: String,
        pre_instance_id: String,
        daw_session_id: String,
        host_process_id: u32,
    ) -> Self {
        Self::new_single_named(
            project_hash,
            originator_post_instance_id,
            pre_instance_id,
            daw_session_id,
            host_process_id,
            None,
        )
    }

    pub fn new_single_named(
        project_hash: String,
        originator_post_instance_id: String,
        pre_instance_id: String,
        daw_session_id: String,
        host_process_id: u32,
        display_name: Option<String>,
    ) -> Self {
        Self::new_for_named_members(
            originator_post_instance_id.clone(),
            daw_session_id,
            host_process_id,
            vec![(
                CaptureGenerationMember {
                    project_hash,
                    post_instance_id: originator_post_instance_id,
                    pre_instance_id,
                    record_session_id: String::new(),
                },
                display_name,
            )],
        )
    }

    pub fn new_for_members(
        originator_post_instance_id: String,
        daw_session_id: String,
        host_process_id: u32,
        members: Vec<CaptureGenerationMember>,
    ) -> Self {
        Self::new_for_named_members(
            originator_post_instance_id,
            daw_session_id,
            host_process_id,
            members.into_iter().map(|member| (member, None)).collect(),
        )
    }

    pub fn new_for_named_members(
        originator_post_instance_id: String,
        daw_session_id: String,
        host_process_id: u32,
        mut named_members: Vec<(CaptureGenerationMember, Option<String>)>,
    ) -> Self {
        named_members.sort_by(|a, b| a.0.cmp(&b.0));
        named_members.dedup_by(|a, b| a.0 == b.0);
        let mut members = Vec::with_capacity(named_members.len());
        let mut member_identities = Vec::with_capacity(named_members.len());
        for (mut member, display_name) in named_members {
            if member.record_session_id.trim().is_empty() {
                member.record_session_id = Uuid::new_v4().to_string();
            }
            let display_name = crate::channel_identity::display_name_snapshot(
                display_name.as_deref().unwrap_or_default(),
            );
            let channel_role = display_name
                .as_deref()
                .and_then(crate::channel_identity::canonical_channel_role)
                .map(str::to_string);
            member_identities.push(CaptureGenerationMemberIdentity {
                pair_key: member.record_session_id.clone(),
                display_name,
                channel_key: member.pre_instance_id.clone(),
                channel_role,
            });
            members.push(member);
        }
        Self {
            schema_version: CAPTURE_GENERATION_SCHEMA.to_string(),
            capture_generation_id: Uuid::new_v4().to_string(),
            originator_post_instance_id,
            daw_session_id,
            host_process_id,
            started_at_ms: chrono::Utc::now().timestamp_millis(),
            members,
            member_identities,
        }
    }

    pub fn is_valid(&self) -> bool {
        let unique_pre_members = self
            .members
            .iter()
            .filter(|member| !member.pre_instance_id.trim().is_empty())
            .map(|member| (&member.project_hash, &member.pre_instance_id))
            .collect::<std::collections::BTreeSet<_>>();
        let unique_identity_channels = self
            .member_identities
            .iter()
            .map(|identity| identity.channel_key.as_str())
            .collect::<std::collections::BTreeSet<_>>();
        let identities_valid =
            self.member_identities.is_empty()
                || (self.member_identities.len() == self.members.len()
                    && unique_identity_channels.len() == self.member_identities.len()
                    && self.member_identities.iter().zip(&self.members).all(
                        |(identity, member)| {
                            identity.pair_key == member.record_session_id
                                && identity.channel_key == member.pre_instance_id
                                && identity
                                    .display_name
                                    .as_deref()
                                    .is_none_or(|name| !name.trim().is_empty())
                                && identity.channel_role.as_deref()
                                    == identity
                                        .display_name
                                        .as_deref()
                                        .and_then(crate::channel_identity::canonical_channel_role)
                        },
                    ));
        self.schema_version == CAPTURE_GENERATION_SCHEMA
            && Uuid::parse_str(self.capture_generation_id.trim()).is_ok()
            && !self.originator_post_instance_id.trim().is_empty()
            && self.started_at_ms > 0
            && !self.members.is_empty()
            && self.members.len() <= MAX_CAPTURE_GENERATION_MEMBERS
            && self.members.iter().all(|member| {
                !member.project_hash.trim().is_empty()
                    && !member.post_instance_id.trim().is_empty()
                    && !member.pre_instance_id.trim().is_empty()
                    && Uuid::parse_str(member.record_session_id.trim()).is_ok()
            })
            && self.members.windows(2).all(|pair| {
                pair[0].project_hash != pair[1].project_hash
                    || pair[0].post_instance_id != pair[1].post_instance_id
            })
            && unique_pre_members.len()
                == self
                    .members
                    .iter()
                    .filter(|member| !member.pre_instance_id.trim().is_empty())
                    .count()
            && self
                .members
                .iter()
                .any(|member| member.post_instance_id == self.originator_post_instance_id)
            && identities_valid
    }

    pub fn member(
        &self,
        project_hash: &str,
        post_instance_id: &str,
    ) -> Option<&CaptureGenerationMember> {
        self.members.iter().find(|member| {
            member.project_hash == project_hash && member.post_instance_id == post_instance_id
        })
    }

    pub fn member_identity(
        &self,
        record_session_id: &str,
    ) -> Option<&CaptureGenerationMemberIdentity> {
        self.member_identities
            .iter()
            .find(|identity| identity.pair_key == record_session_id)
    }
}

pub fn generation_dir(base_dir: &Path, project_hash: &str) -> PathBuf {
    let project_hash =
        crate::path_identity::guard_path_component(project_hash, "capture_generation.project_hash");
    base_dir
        .join(&*project_hash)
        .join(CAPTURE_GENERATION_SUBDIR)
}

pub fn current_generation_path(base_dir: &Path, project_hash: &str) -> PathBuf {
    generation_dir(base_dir, project_hash).join(CAPTURE_GENERATION_CURRENT)
}

/// Installation-wide pointer to the one generation currently owned by Record.
/// Kirin OS reads this exact file on Drop, then follows the immutable member roster. It
/// never needs to discover projects by walking `/tmp/kirin` or plugin-data history.
pub fn active_generation_path(base_dir: &Path) -> PathBuf {
    base_dir
        .join(CAPTURE_GENERATION_SUBDIR)
        .join(CAPTURE_GENERATION_CURRENT)
}

/// Producer-only preparation pointer. PRE/POST workers may arm an exact member while this
/// pointer matches, but Kirin OS must never treat it as a Drop/TRACE commit barrier. The
/// installation-wide `current.json` remains the only consumer-authoritative generation.
pub fn preparing_generation_path(base_dir: &Path) -> PathBuf {
    base_dir
        .join(CAPTURE_GENERATION_SUBDIR)
        .join(CAPTURE_GENERATION_PREPARING)
}

/// Immutable roster address. `active/current.json` is only a discovery pointer and may advance
/// to the next Record before an earlier WAV is Dropped.
pub fn archived_generation_path(
    base_dir: &Path,
    capture_generation_id: &str,
    started_at_ms: i64,
) -> PathBuf {
    let generation_id = crate::path_identity::guard_path_component(
        capture_generation_id,
        "capture_generation.archive.generation_id",
    );
    base_dir
        .join(CAPTURE_GENERATION_SUBDIR)
        .join(CAPTURE_GENERATION_ARCHIVE_SUBDIR)
        .join(format!("{generation_id}.{started_at_ms}.json"))
}

pub fn archive_generation(
    base_dir: &Path,
    generation: &CaptureGeneration,
) -> Result<(), CaptureGenerationError> {
    if !generation.is_valid() {
        return Err(CaptureGenerationError::Invalid);
    }
    crate::atomic_file::write_bytes_immutable(
        &archived_generation_path(
            base_dir,
            &generation.capture_generation_id,
            generation.started_at_ms,
        ),
        &serde_json::to_vec(generation)?,
    )?;
    Ok(())
}

pub fn read_archived_generation(
    base_dir: &Path,
    capture_generation_id: &str,
    started_at_ms: i64,
) -> Result<Option<CaptureGeneration>, CaptureGenerationError> {
    read_generation_file(&archived_generation_path(
        base_dir,
        capture_generation_id,
        started_at_ms,
    ))
}

pub fn publish_current_generation(
    base_dir: &Path,
    project_hash: &str,
    generation: &CaptureGeneration,
) -> Result<(), CaptureGenerationError> {
    if !generation.is_valid() {
        return Err(CaptureGenerationError::Invalid);
    }
    let json = serde_json::to_vec(generation)?;
    crate::atomic_file::write_bytes_atomic_durable(
        &current_generation_path(base_dir, project_hash),
        &json,
    )?;
    Ok(())
}

pub fn read_current_generation(
    base_dir: &Path,
    project_hash: &str,
) -> Result<Option<CaptureGeneration>, CaptureGenerationError> {
    let bytes = match fs::read(current_generation_path(base_dir, project_hash)) {
        Ok(bytes) => bytes,
        Err(error) if error.kind() == io::ErrorKind::NotFound => return Ok(None),
        Err(error) => return Err(error.into()),
    };
    let generation: CaptureGeneration = serde_json::from_slice(&bytes)?;
    if !generation.is_valid() {
        return Err(CaptureGenerationError::Invalid);
    }
    Ok(Some(generation))
}

pub fn read_active_generation(
    base_dir: &Path,
) -> Result<Option<CaptureGeneration>, CaptureGenerationError> {
    read_generation_file(&active_generation_path(base_dir))
}

pub fn read_preparing_generation(
    base_dir: &Path,
) -> Result<Option<CaptureGeneration>, CaptureGenerationError> {
    read_generation_file(&preparing_generation_path(base_dir))
}

/// Resolve the immutable generation addressed by a Stop from one POST. A producer-owned
/// `preparing.json` is newer than the retained consumer `active/current.json`, so it must win
/// whenever it contains this exact member. This prevents a concurrent Stop from terminalizing
/// the previous active generation during the prepare→commit interval.
pub fn read_stop_target_generation(
    base_dir: &Path,
    project_hash: &str,
    post_instance_id: &str,
) -> Result<Option<CaptureGeneration>, CaptureGenerationError> {
    let owns_exact_member = |generation: &CaptureGeneration| {
        generation.members.iter().any(|member| {
            member.project_hash == project_hash && member.post_instance_id == post_instance_id
        })
    };
    if let Some(preparing) = read_preparing_generation(base_dir)? {
        if owns_exact_member(&preparing) {
            return Ok(Some(preparing));
        }
    }
    Ok(read_active_generation(base_dir)?.filter(owns_exact_member))
}

/// Resolves one project member against the producer-only preparation barrier. This is the only
/// start authorization used by PRE/POST workers: project-local or active consumer roster data is
/// never enough. Once every writer is ready, promotion removes `preparing.json`; the retained
/// active pointer belongs exclusively to Drop/TRACE and cannot replay an old Record after an IO
/// restart, cache expiry, or upgrade from an older build without terminal markers.
pub fn read_producer_authorized_generation(
    base_dir: &Path,
    project_hash: &str,
    capture_generation_id: &str,
    started_at_ms: i64,
) -> Result<Option<CaptureGeneration>, CaptureGenerationError> {
    // Stop/Drop is an absorbing producer fact. `active/current.json` deliberately remains for
    // Kirin OS to consume, so pointer equality alone must never re-authorize its old broadcasts.
    match crate::capture_generation_lifecycle::read_generation_terminal_recovering(
        base_dir,
        capture_generation_id,
        started_at_ms,
    ) {
        Ok(Some(_)) => return Ok(None),
        Ok(None) => {}
        Err(error) => {
            return Err(CaptureGenerationError::Io(io::Error::new(
                io::ErrorKind::InvalidData,
                format!("capture generation terminal state unreadable: {error}"),
            )))
        }
    }
    let Some(project_generation) = read_current_generation(base_dir, project_hash)? else {
        return Ok(None);
    };
    if project_generation.capture_generation_id != capture_generation_id
        || project_generation.started_at_ms != started_at_ms
    {
        return Ok(None);
    }

    let preparation_matches = |generation: &CaptureGeneration| {
        generation.capture_generation_id == project_generation.capture_generation_id
            && generation.started_at_ms == project_generation.started_at_ms
    };
    if read_preparing_generation(base_dir)?
        .as_ref()
        .is_some_and(preparation_matches)
    {
        return Ok(Some(project_generation));
    }
    Ok(None)
}

fn read_generation_file(path: &Path) -> Result<Option<CaptureGeneration>, CaptureGenerationError> {
    let bytes = match fs::read(path) {
        Ok(bytes) => bytes,
        Err(error) if error.kind() == io::ErrorKind::NotFound => return Ok(None),
        Err(error) => return Err(error.into()),
    };
    let generation: CaptureGeneration = serde_json::from_slice(&bytes)?;
    if !generation.is_valid() {
        return Err(CaptureGenerationError::Invalid);
    }
    Ok(Some(generation))
}

#[derive(Debug)]
pub enum CaptureGenerationError {
    Io(io::Error),
    Serde(serde_json::Error),
    Invalid,
}

impl std::fmt::Display for CaptureGenerationError {
    fn fmt(&self, formatter: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            Self::Io(error) => write!(formatter, "IO error: {error}"),
            Self::Serde(error) => write!(formatter, "JSON error: {error}"),
            Self::Invalid => write!(formatter, "invalid capture generation"),
        }
    }
}

impl std::error::Error for CaptureGenerationError {}

impl From<io::Error> for CaptureGenerationError {
    fn from(error: io::Error) -> Self {
        Self::Io(error)
    }
}

impl From<serde_json::Error> for CaptureGenerationError {
    fn from(error: serde_json::Error) -> Self {
        Self::Serde(error)
    }
}

#[cfg(test)]
#[path = "capture_generation_tests.rs"]
mod tests;

#[cfg(feature = "test-support")]
#[path = "record_fixture.rs"]
pub mod record_fixture;
