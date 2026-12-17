//! Non-RT A/B slots for independently completed AUTO runs.
//! This is not a live pair, a writer, or a source of cross-slot delta.
use crate::measure_export::{validate, MeasureDocument, Source};
use crate::measure_probe_signal::RESPONSE_FRAMES;
use sha2::{Digest, Sha256};

pub const MAX_SLOT_LABEL_CHARS: usize = 128;
// One sweep can retain PRE, POST, difference, phase and delay on their
// complete grids. Local comparison has its own memory bound and does not
// serialize a document just to decide whether to keep it.
const MAX_SLOT_CELLS: usize = 5 * (RESPONSE_FRAMES as usize / 2 + 2) + 16_384;
const MAX_PLAN_VALUES: usize = RESPONSE_FRAMES as usize;
const MAX_SLOT_ROWS: usize = 256;
const MAX_SLOT_TEXT_BYTES: usize = 64 * 1024;

fn bounded_slot_document(document: &MeasureDocument) -> bool {
    let plan = &document.plan;
    if document.results.len() > MAX_SLOT_ROWS
        || plan
            .frequencies_hz
            .len()
            .saturating_add(plan.levels_dbfs.len())
            .saturating_add(plan.step_frames.len())
            > MAX_PLAN_VALUES
    {
        return false;
    }
    let metadata = [
        document.hypha_version.as_str(),
        &document.os,
        &document.daw,
        &document.project_hash,
        &document.pre_instance_id,
        &document.post_instance_id,
        &document.pair_name,
        &document.condition_name,
        document.judgment.as_deref().unwrap_or(""),
        &plan.id,
        plan.calibration_id.as_deref().unwrap_or(""),
    ];
    let fixed_text = metadata
        .into_iter()
        .fold(0_usize, |n, s| n.saturating_add(s.len()));
    let (cells, text) = document
        .results
        .iter()
        .fold((0_usize, fixed_text), |(n, text), row| {
            (
                n.saturating_add(1).saturating_add(row.curve.len()),
                text.saturating_add(row.id.len())
                    .saturating_add(row.unit.len()),
            )
        });
    cells <= MAX_SLOT_CELLS && text <= MAX_SLOT_TEXT_BYTES
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Slot {
    A,
    B,
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum SlotError {
    MissingResultOrLabel,
    MissingSignalPlan,
    InvalidDocument,
    MissingA,
    MissingB,
    DifferentPlan,
}

pub struct SlotResult {
    chain: String,
    plan_sha256: [u8; 32],
    document: MeasureDocument,
}

impl SlotResult {
    /// The product caller must supply a document from its accepted AUTO ticket.
    pub fn new(chain: String, document: &MeasureDocument) -> Result<Self, SlotError> {
        if chain.trim().is_empty()
            || chain.chars().count() > MAX_SLOT_LABEL_CHARS
            || document.results.is_empty()
        {
            return Err(SlotError::MissingResultOrLabel);
        }
        if document.source != Source::Signal || document.plan.signal.is_none() {
            return Err(SlotError::MissingSignalPlan);
        }
        if !bounded_slot_document(document) {
            return Err(SlotError::InvalidDocument);
        }
        validate(document).map_err(|_| SlotError::InvalidDocument)?;
        // The run's display ID is not a stimulus setting. Keep it in the
        // original document and hash the exact plan contents and sampling rate.
        let mut plan = document.plan.clone();
        plan.id.clear();
        let key = serde_json::to_vec(&(document.sample_rate_hz, document.buffer_frames, plan))
            .map_err(|_| SlotError::InvalidDocument)?;
        Ok(Self {
            chain,
            plan_sha256: Sha256::digest(key).into(),
            document: document.clone(),
        })
    }

    pub fn chain(&self) -> &str {
        &self.chain
    }

    pub fn plan_sha256(&self) -> [u8; 32] {
        self.plan_sha256
    }

    pub fn document(&self) -> &MeasureDocument {
        &self.document
    }
}

#[derive(Default)]
pub struct MeasureAbSlots {
    a: Option<SlotResult>,
    b: Option<SlotResult>,
}

impl MeasureAbSlots {
    pub fn replace(&mut self, slot: Slot, entry: SlotResult) {
        match slot {
            Slot::A => self.a = Some(entry),
            Slot::B => self.b = Some(entry),
        }
    }

    pub fn selected(&self, slot: Slot) -> Option<&SlotResult> {
        match slot {
            Slot::A => self.a.as_ref(),
            Slot::B => self.b.as_ref(),
        }
    }

    pub fn overlay(&self) -> Result<(&SlotResult, &SlotResult), SlotError> {
        let a = self.a.as_ref().ok_or(SlotError::MissingA)?;
        let b = self.b.as_ref().ok_or(SlotError::MissingB)?;
        if a.plan_sha256 != b.plan_sha256 {
            return Err(SlotError::DifferentPlan);
        }
        Ok((a, b))
    }
}
