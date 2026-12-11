//! Non-RT A/B slots for independently completed AUTO runs.
//! This is not a live pair, a writer, or a source of cross-slot delta.
use crate::measure_export::{check_local_json_size, MeasureDocument, Source};
use sha2::{Digest, Sha256};

pub const MAX_SLOT_LABEL_CHARS: usize = 128;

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
    pub fn new(chain: String, document: MeasureDocument) -> Result<Self, SlotError> {
        if chain.trim().is_empty()
            || chain.chars().count() > MAX_SLOT_LABEL_CHARS
            || document.results.is_empty()
        {
            return Err(SlotError::MissingResultOrLabel);
        }
        if document.source != Source::Signal || document.plan.signal.is_none() {
            return Err(SlotError::MissingSignalPlan);
        }
        check_local_json_size(&document).map_err(|_| SlotError::InvalidDocument)?;
        // The run's display ID is not a stimulus setting. Keep it in the
        // original document and hash the exact plan contents and sampling rate.
        let mut plan = document.plan.clone();
        plan.id.clear();
        let key = serde_json::to_vec(&(document.sample_rate_hz, document.buffer_frames, plan))
            .map_err(|_| SlotError::InvalidDocument)?;
        Ok(Self {
            chain,
            plan_sha256: Sha256::digest(key).into(),
            document,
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
