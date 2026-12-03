//! Failure-only reads of this synthetic generation's writer claims. Never producer authority.
use kirin_measure::{is_path_safe_component, CaptureGeneration, CaptureGenerationMember};
use serde_json::{json, Value};
use std::fs::File;
use std::io::{ErrorKind, Read};
use std::path::Path;

const CLAIM_SCHEMA: &str = "record_writer_claim.v1";
const MAX_CLAIM_BYTES: u64 = 64 * 1024;

pub(super) fn writer_summary(root: &Path, generation: &CaptureGeneration) -> Vec<Value> {
    generation
        .members
        .iter()
        .flat_map(|member| {
            [
                ("pre", member.pre_instance_id.as_str()),
                ("post", member.post_instance_id.as_str()),
            ]
            .into_iter()
            .map(move |(role, instance)| read_writer(root, generation, member, role, instance))
        })
        .collect()
}

fn read_json(path: &Path) -> Result<Option<Value>, &'static str> {
    let metadata = match std::fs::symlink_metadata(path) {
        Ok(metadata) if metadata.is_file() => metadata,
        Ok(_) => return Err("not-regular"),
        Err(error) if error.kind() == ErrorKind::NotFound => return Ok(None),
        Err(_) => return Err("unavailable"),
    };
    if metadata.len() > MAX_CLAIM_BYTES {
        return Err("too-large");
    }
    let mut bytes = Vec::new();
    File::open(path)
        .map_err(|_| "unavailable")?
        .take(MAX_CLAIM_BYTES + 1)
        .read_to_end(&mut bytes)
        .map_err(|_| "unavailable")?;
    if bytes.len() as u64 > MAX_CLAIM_BYTES {
        return Err("too-large");
    }
    serde_json::from_slice(&bytes)
        .map(Some)
        .map_err(|_| "invalid-json")
}

fn read_writer(
    root: &Path,
    generation: &CaptureGeneration,
    member: &CaptureGenerationMember,
    role: &str,
    instance: &str,
) -> Value {
    let result_for = |claim: &str| json!({ "role": role, "instance": instance, "claim": claim });
    // The diagnostics never normalize an unproven component or scan for a replacement claim.
    if ![
        member.project_hash.as_str(),
        member.record_session_id.as_str(),
        instance,
    ]
    .into_iter()
    .all(is_path_safe_component)
    {
        return result_for("unsupported-identity");
    }
    let directory = root
        .join(&member.project_hash)
        .join("record_writer_claim")
        .join(&member.record_session_id);
    let path = directory.join(format!("{role}__{instance}.json"));
    let claim = match read_json(&path) {
        Ok(Some(claim)) if claim["schema_version"].as_str() == Some(CLAIM_SCHEMA) => claim,
        Ok(Some(_)) => return result_for("unknown-schema"),
        Ok(None) => return result_for("missing"),
        Err(reason) => return result_for(reason),
    };

    let owner = claim["owner_id"].as_str().filter(|owner| !owner.is_empty());
    let state_path = directory.join(format!("{role}__{instance}.json.state"));
    let (sidecar, state) = match read_json(&state_path) {
        Ok(Some(state))
            if owner.is_some()
                && state["owner_id"].as_str() == owner
                && state["schema_version"].as_str() == Some(CLAIM_SCHEMA) =>
        {
            (Some(state), "same-owner")
        }
        Ok(Some(_)) => (None, "unmatched"),
        Ok(None) => (None, "absent"),
        Err(reason) => (None, reason),
    };
    let marker = |key: &str| {
        sidecar
            .as_ref()
            .and_then(|value| value[key].as_i64())
            .or_else(|| claim[key].as_i64())
            .is_some()
    };
    json!({
        "role": role,
        "instance": instance,
        "claim": "present",
        "state": state,
        "ready_marker": marker("ready_at_ms"),
        "closed_marker": marker("closed_at_ms"),
        "generation_matches": claim["capture_generation_id"].as_str() == Some(generation.capture_generation_id.as_str()),
        "start_matches": claim["generation_started_at_ms"].as_i64() == Some(generation.started_at_ms),
        "member_matches": claim["project_hash"].as_str() == Some(member.project_hash.as_str())
            && claim["record_session_id"].as_str() == Some(member.record_session_id.as_str())
            && claim["instance_id"].as_str() == Some(instance) && claim["role"].as_str() == Some(role),
        "host_matches": claim["host_process_id"].as_u64() == Some(u64::from(generation.host_process_id)),
    })
}
