//! Build one local v1 document from a completed, observed work item.
//! The caller still owns capture provenance and non-RT ticket delivery.
use std::{
    collections::HashSet,
    num::{NonZeroU32, NonZeroU64},
};

use crate::measure_export::{validate, ExportError, MeasureDocument, Metric, SCHEMA_VERSION};
use crate::measure_result_owner::MeasureRunContext;

#[path = "measure_completed_response.rs"]
mod response;
pub use response::{completed_added_response_metric, completed_response_metric};

pub struct CompletedRepeat {
    pub capture_id: NonZeroU64,
    pub frames: u64,
}

pub struct CompletedLocalMeasurement {
    /// Observed capture identity, source and plan, not the editor's selection.
    pub observed_context: MeasureRunContext,
    pub observed_points: u32,
    /// Readback from each repeat, including the prefix when the plan has one.
    pub observed_repeats: Vec<CompletedRepeat>,
    pub measured_at_unix_ms: u64,
    pub hypha_version: String,
    pub os: String,
    pub daw: String,
    pub pair_name: String,
    pub condition_name: String,
    /// Canonical metric IDs with their measured/missing states. A completed
    /// capture may still leave individual calculations unavailable.
    pub results: Vec<Metric>,
}

#[derive(Debug)]
pub enum CompletedDocumentError {
    DifferentCapture,
    IncompleteObservation,
    InvalidDocument(ExportError),
}

pub fn completed_local_document(
    expected: MeasureRunContext,
    expected_points: NonZeroU32,
    observed: CompletedLocalMeasurement,
) -> Result<MeasureDocument, CompletedDocumentError> {
    if observed.observed_context != expected {
        return Err(CompletedDocumentError::DifferentCapture);
    }
    let Some(frames) = expected.plan.recorded_capture_frames() else {
        return Err(CompletedDocumentError::IncompleteObservation);
    };
    let mut capture_ids = HashSet::new();
    if frames == 0
        || observed.observed_points != expected_points.get()
        || observed.observed_repeats.len() != usize::from(expected.plan.repeats)
        || observed
            .observed_repeats
            .iter()
            .any(|repeat| repeat.frames != frames || !capture_ids.insert(repeat.capture_id))
        || observed.results.is_empty()
    {
        return Err(CompletedDocumentError::IncompleteObservation);
    }
    let document = MeasureDocument {
        schema_version: SCHEMA_VERSION,
        hypha_version: observed.hypha_version,
        os: observed.os,
        wrapper: expected.wrapper,
        measured_at_unix_ms: observed.measured_at_unix_ms,
        daw: observed.daw,
        sample_rate_hz: expected.sample_rate_hz,
        buffer_frames: expected.buffer_frames,
        project_hash: expected.project_hash,
        pre_instance_id: expected.pre_instance_id,
        post_instance_id: expected.post_instance_id,
        pair_name: observed.pair_name,
        source: expected.source,
        condition_name: observed.condition_name,
        plan: expected.plan,
        results: observed.results,
        judgment: None,
    };
    validate(&document).map_err(CompletedDocumentError::InvalidDocument)?;
    Ok(document)
}
