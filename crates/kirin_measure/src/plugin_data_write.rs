//! Record JSON persistence; filesystem work remains outside Audio/Measure locks.
use super::{
    compute_checksum, hmac_key, refresh_record_quality, HmacSha256, PluginDataFile,
    PluginDataWriter, WriterError,
};
use hmac::Mac;
use std::path::{Path, PathBuf};

use super::plugin_data_root_from_final_path;

impl PluginDataWriter {
    pub(super) fn write_atomic(&mut self, target_path: PathBuf) -> Result<(), WriterError> {
        self.write_atomic_with_tmp(target_path, self.paths.tmp_path.clone())
    }

    pub(super) fn write_atomic_with_tmp(
        &mut self,
        target_path: PathBuf,
        tmp_path: PathBuf,
    ) -> Result<(), WriterError> {
        let root = plugin_data_root_from_final_path(&self.paths.final_path)
            .filter(|root| !root.as_os_str().is_empty())
            .ok_or_else(|| {
                std::io::Error::new(
                    std::io::ErrorKind::InvalidInput,
                    "record save is missing its configured root",
                )
            })?;
        for file in [&target_path, &tmp_path] {
            let parent = file.parent().ok_or_else(|| {
                std::io::Error::new(
                    std::io::ErrorKind::InvalidInput,
                    "record save requires a parent",
                )
            })?;
            crate::atomic_file::durable::validate_record_parent(&root, parent)?;
        }
        if let Some(parent) = target_path.parent() {
            if !parent.is_dir() {
                crate::atomic_file::durable::create_dir_all(parent)?;
            }
        }
        let json = encode_with_checksum(&mut self.data)?;
        // The take's bytes are on disk before the rename publishes them (best effort, IO thread).
        crate::atomic_file::durable::write(&tmp_path, &json)?;
        crate::atomic_file::durable::rename(&tmp_path, &target_path)?;
        Ok(())
    }
}

pub(super) fn write_plugin_data_atomic(
    path: &Path,
    data: &mut PluginDataFile,
) -> Result<(), WriterError> {
    if data.commit_status.is_some() {
        refresh_record_quality(data);
    }
    let json = encode_with_checksum(data)?;
    crate::atomic_file::write_bytes_atomic_durable(path, &json)?;
    Ok(())
}

const EMPTY_CHECKSUM_SUFFIX: &[u8] = b"\"checksum\":\"\"}";

/// The derived struct serializer puts the unconditional checksum last. HMAC signs that exact
/// empty-checksum JSON; its ASCII hex then occupies the same field without serializing twice.
fn encode_with_checksum(data: &mut PluginDataFile) -> Result<Vec<u8>, WriterError> {
    // A non-finite required number would serialize as null and cannot be read
    // back into Frame's f64. Never publish un-readable Record bytes; no fake floor.
    let frame_finite = |frame: &super::Frame| {
        frame.lufs_m.is_finite()
            && frame.true_peak.is_finite()
            && frame.crest.is_finite()
            && frame
                .n_prime
                .as_ref()
                .is_none_or(|xs| xs.iter().all(|x| x.is_finite()))
            && [frame.n_prime_total, frame.sharpness, frame.psr]
                .iter()
                .all(|v| v.is_none_or(f64::is_finite))
    };
    if !data.frames.iter().all(frame_finite)
        || !data.trace_context_frames.iter().all(frame_finite)
        || !data
            .trace_clock_observations
            .iter()
            .all(|v| frame_finite(&v.frame))
        || data
            .psb_snapshots
            .as_ref()
            .is_some_and(|xs| xs.iter().any(|v| v.psb.iter().any(|x| !x.is_finite())))
        || data
            .trace_context_psb_snapshots
            .iter()
            .any(|v| v.psb.iter().any(|x| !x.is_finite()))
        || [
            data.lufs_i,
            data.lra,
            data.plr,
            data.trace_pair_alignment_score,
        ]
        .iter()
        .any(|v| v.is_some_and(|x| !x.is_finite()))
    {
        return Err(std::io::Error::new(
            std::io::ErrorKind::InvalidData,
            "Record contains an unavailable numeric field",
        )
        .into());
    }
    encode_using(data, serde_json::to_vec, serde_json::to_vec)
}

struct RestoreChecksum<'a> {
    data: &'a mut PluginDataFile,
    previous: String,
}

impl Drop for RestoreChecksum<'_> {
    fn drop(&mut self) {
        self.data.checksum = std::mem::take(&mut self.previous);
    }
}

fn encode_using(
    data: &mut PluginDataFile,
    serialize: impl FnOnce(&PluginDataFile) -> Result<Vec<u8>, serde_json::Error>,
    serialize_fallback: impl FnOnce(&PluginDataFile) -> Result<Vec<u8>, serde_json::Error>,
) -> Result<Vec<u8>, WriterError> {
    let previous = std::mem::take(&mut data.checksum);
    let mut guard = RestoreChecksum { data, previous };
    let mut bytes = serialize(&*guard.data)?;
    if !bytes.ends_with(EMPTY_CHECKSUM_SUFFIX) {
        // A future unsupported serializer shape retains the legacy path; never search nested
        // user strings or publish bytes whose final checksum field cannot be established.
        guard.data.checksum = compute_checksum(guard.data)?;
        let bytes = serialize_fallback(&*guard.data)?;
        guard.previous = std::mem::take(&mut guard.data.checksum);
        return Ok(bytes);
    }
    let mut mac =
        HmacSha256::new_from_slice(hmac_key()).expect("HMAC-SHA256 accepts any key length");
    mac.update(&bytes);
    let checksum = hex::encode(mac.finalize().into_bytes());
    bytes.truncate(bytes.len() - 2);
    bytes.extend_from_slice(checksum.as_bytes());
    bytes.extend_from_slice(b"\"}");
    guard.previous = checksum;
    Ok(bytes)
}

#[cfg(test)]
#[path = "plugin_data_write_tests.rs"]
mod tests;
