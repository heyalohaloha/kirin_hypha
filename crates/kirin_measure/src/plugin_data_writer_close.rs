//! Close receipts distinguish a durable staged side, published pair and diagnostics.
use super::*;
use crate::record_display::RecordArtifact;

impl PluginDataWriter {
    /// status=closed に変更して最終 flush。正常終了時に呼ぶ。
    pub(crate) fn close_with_outcome(mut self) -> Result<RecordArtifact, WriterError> {
        self.data.status = Status::Closed;
        let integrity_reasons = self.commit_integrity_reasons();
        if !integrity_reasons.is_empty() {
            self.data.integrity_degraded = true;
            for reason in integrity_reasons {
                self.add_integrity_reason(reason);
            }
        }
        let reasons = self.commit_failure_reasons();
        let outcome = if reasons.is_empty() {
            self.data.commit_status = Some("pair_pending".to_string());
            refresh_record_quality(&mut self.data);
            let self_paths = self_paths_for(&self.paths, &self.data);
            self.write_atomic_with_tmp(
                self_paths.pair_pending_path.clone(),
                sibling_tmp_path(&self_paths.pair_pending_path),
            )?;
            match try_finalize_pair_session(&self.paths, &self.data) {
                Ok(status) => status,
                Err(e) => {
                    log::warn!("[pair_record_session] finalize attempt failed: {}", e);
                    RecordArtifact::PairPending
                }
            }
        } else {
            self.data.commit_status = Some("failed".to_string());
            self.data.validity = false;
            self.data.integrity_degraded = true;
            for reason in reasons {
                self.add_integrity_reason(reason);
            }
            refresh_record_quality(&mut self.data);
            let self_paths = self_paths_for(&self.paths, &self.data);
            self.write_atomic_with_tmp(
                self_paths.failed_path.clone(),
                sibling_tmp_path(&self_paths.failed_path),
            )?;
            mark_pair_expected_metadata_consumed(&self.paths, &self.data);
            RecordArtifact::Diagnostic
        };
        let _ = fs::remove_file(&self.paths.staging_path);
        Ok(outcome)
    }
}

pub(super) fn try_finalize_pair_session(
    paths: &WriterPaths,
    data: &PluginDataFile,
) -> Result<RecordArtifact, WriterError> {
    let self_paths = self_paths_for(paths, data);
    let Some(peer_paths) = peer_paths_for(paths, data) else {
        return Ok(RecordArtifact::PairPending);
    };
    if !peer_paths.pair_pending_path.exists() {
        return Ok(RecordArtifact::PairPending);
    }
    let self_pending = self_paths.pair_pending_path.clone();
    let mut self_data = read_plugin_data_file(&self_pending)?;
    let mut peer_data = read_plugin_data_file(&peer_paths.pair_pending_path)?;
    let embedded_expected = match (&self_data.expected_wav, &peer_data.expected_wav) {
        (Some(left), Some(right)) if left == right && left.is_usable() => Some(left.clone()),
        _ => None,
    };
    let plugin_data_root = plugin_data_root_from_final_path(&paths.final_path);
    let late_expected = plugin_data_root.as_ref().and_then(|root| {
        let project = crate::path_identity::guard_path_component(
            &self_data.project_hash,
            "pair_record_session.expected.project_hash",
        );
        let project_dir = root.join(project.as_ref());
        read_late_expected_metadata_from_project_dir(&project_dir).filter(|expected| {
            pair_has_exact_expected_claim(root, &self_data, &peer_data, expected)
        })
    });
    let pair_expected = embedded_expected.or(late_expected);
    let needs_wav_binding = !crate::trace_alignment::has_canonical_wav_reference(&self_data)
        || !crate::trace_alignment::has_canonical_wav_reference(&peer_data)
        || self_data.trace_pair_wav_start_basis.is_none()
        || peer_data.trace_pair_wav_start_basis.is_none();
    if needs_wav_binding {
        if let Some(expected) = pair_expected.as_ref() {
            let mut normalized_self = self_data.clone();
            let mut normalized_peer = peer_data.clone();
            if normalize_late_expected_pair(&mut normalized_self, &mut normalized_peer, expected) {
                self_data = normalized_self;
                peer_data = normalized_peer;
            }
        }
    }
    synchronize_pair_annotations(&mut self_data, &mut peer_data);
    let content_alignment = crate::trace_alignment::canonical_wav_alignment(&self_data, &peer_data);
    let reasons = pair_publish_failure_reasons(&self_data, &peer_data);
    let visibility_reasons = pair_visibility_failure_reasons(&self_data, &peer_data);
    let timing_exact = content_alignment.is_some() && reasons.is_empty();
    let measured_wav_fallback = !timing_exact
        && visibility_reasons.is_empty()
        && self_data.trace_time_axis.as_deref() == Some(crate::trace_alignment::TRACE_TIME_AXIS)
        && peer_data.trace_time_axis.as_deref() == Some(crate::trace_alignment::TRACE_TIME_AXIS);
    if measured_wav_fallback && prepare_late_expected_pair(&mut self_data, &mut peer_data) {
        publish_pair_committed_files(
            paths,
            &self_paths,
            &mut self_data,
            &peer_paths,
            &mut peer_data,
        )?;
        mark_pair_expected_metadata_consumed(paths, &self_data);
        let _ = fs::remove_file(&self_pending);
        let _ = fs::remove_file(&peer_paths.pair_pending_path);
        log::info!(
            "[pair_record_session] published measured fallback session={}",
            self_data.record_session_id.as_deref().unwrap_or("")
        );
        return Ok(RecordArtifact::Published);
    }
    if !timing_exact {
        let expected_metadata_was_lost = reasons.contains(&"missing_expected_wav_metadata")
            && [&self_data, &peer_data].iter().any(|data| {
                data.bounce_take
                    .as_ref()
                    .is_some_and(|take| take.source == BOUNCE_SOURCE_EXPECTED_WAV)
            });
        let wav_bound_nonempty_pair_is_invalid = !self_data.frames.is_empty()
            && !peer_data.frames.is_empty()
            && self_data.trace_time_axis.as_deref()
                == Some(crate::trace_alignment::TRACE_TIME_AXIS)
            && peer_data.trace_time_axis.as_deref()
                == Some(crate::trace_alignment::TRACE_TIME_AXIS)
            && !reasons.is_empty();
        if !expected_metadata_was_lost && !wav_bound_nonempty_pair_is_invalid {
            return Ok(RecordArtifact::PairPending);
        }
        fail_pair_pending(
            &self_paths.failed_path,
            &self_pending,
            &mut self_data,
            reasons.as_slice(),
        )?;
        fail_pair_pending(
            &peer_paths.failed_path,
            &peer_paths.pair_pending_path,
            &mut peer_data,
            reasons.as_slice(),
        )?;
        mark_pair_expected_metadata_consumed(paths, &self_data);
        log::warn!(
            "[pair_record_session] quarantined pair session={:?} reasons={:?}",
            self_data.record_session_id,
            reasons
        );
        return Ok(RecordArtifact::Diagnostic);
    }
    let content_alignment = content_alignment.expect("checked exact WAV alignment");
    self_data.trace_content_alignment = Some(content_alignment.clone());
    peer_data.trace_content_alignment = Some(content_alignment);
    self_data.trace_pair_offset_samples = None;
    peer_data.trace_pair_offset_samples = None;
    self_data.trace_pair_alignment_score = None;
    peer_data.trace_pair_alignment_score = None;
    self_data.trace_context_frames.clear();
    peer_data.trace_context_frames.clear();
    self_data.trace_context_slot_positions.clear();
    peer_data.trace_context_slot_positions.clear();
    self_data.trace_pair_wav_start_basis = None;
    peer_data.trace_pair_wav_start_basis = None;
    self_data.trace_context_psb_snapshots.clear();
    peer_data.trace_context_psb_snapshots.clear();
    let integrity_reasons = pair_publish_integrity_reasons(&self_data, &peer_data);
    add_integrity_reasons(&mut self_data, &integrity_reasons);
    add_integrity_reasons(&mut peer_data, &integrity_reasons);
    let reasons = pair_publish_failure_reasons(&self_data, &peer_data);
    if reasons.is_empty() {
        self_data.commit_status = Some("committed".to_string());
        peer_data.commit_status = Some("committed".to_string());
        refresh_record_quality(&mut self_data);
        refresh_record_quality(&mut peer_data);
        publish_pair_committed_files(
            paths,
            &self_paths,
            &mut self_data,
            &peer_paths,
            &mut peer_data,
        )?;
        mark_pair_expected_metadata_consumed(paths, &self_data);
        let _ = fs::remove_file(&self_pending);
        let _ = fs::remove_file(&peer_paths.pair_pending_path);
        let manifest = pair_commit_manifest_path(paths, &self_data)
            .map(|path| path.display().to_string())
            .unwrap_or_else(|_| "<unknown>".to_string());
        log::info!(
            "[pair_record_session] published session={} manifest={}",
            self_data.record_session_id.as_deref().unwrap_or(""),
            manifest
        );
        Ok(RecordArtifact::Published)
    } else {
        fail_pair_pending(
            &self_paths.failed_path,
            &self_pending,
            &mut self_data,
            reasons.as_slice(),
        )?;
        fail_pair_pending(
            &peer_paths.failed_path,
            &peer_paths.pair_pending_path,
            &mut peer_data,
            reasons.as_slice(),
        )?;
        mark_pair_expected_metadata_consumed(paths, &self_data);
        log::warn!(
            "[pair_record_session] quarantined pair session={:?} reasons={:?}",
            self_data.record_session_id,
            reasons
        );
        Ok(RecordArtifact::Diagnostic)
    }
}
