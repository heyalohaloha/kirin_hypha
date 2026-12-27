//! MEASURE cross-package data, not authorisation. Never infer an approval
//! from a stored snapshot or reconstructed UI label.
use crate::measure_probe_gate::qualification::{ExactHost, ProbeCallbackFormat};
use std::num::NonZeroU64 as Id;

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct HostEvidence<'a> {
    pub host: ExactHost<'a>,
    pub callback: ProbeCallbackFormat,
    pub clock_source: u8,
    pub clock_epoch: Id,
}

#[derive(Clone, Debug, Eq, PartialEq)]
pub struct PairKey {
    pub build: String,
    pub process: u32,
    pub project: String,
    pub pre_id: String,
    pub post_id: String,
    pub pair: Id,
    pub pre: ProbeCallbackFormat,
    pub post: ProbeCallbackFormat,
    pub clock: Id,
    pub clock_epoch: Id,
    pub clock_source: u8,
}

#[derive(Clone, Debug, Eq, PartialEq)]
pub struct PreparedRun {
    pub pair: PairKey,
    pub plan: Id,
    pub run: Id,
    pub take: Id,
}

#[derive(Clone, Debug, Eq, PartialEq)]
pub struct ArmedRun {
    pub prepared: PreparedRun,
    pub publication: Id,
}

/// Not cloneable. The explicit press belongs to this generation only.
pub struct RunPermit {
    armed: ArmedRun,
    press: Id,
    approved: Box<[RecipeTicket]>,
    next: usize,
}
impl RunPermit {
    pub fn bounded(armed: ArmedRun, press: Id, approved: Box<[RecipeTicket]>) -> Option<Self> {
        if approved.is_empty()
            || approved.iter().enumerate().any(|(i, t)| {
                t.origin.run != armed.prepared.run
                    || t.origin.ordinal.get() != i as u64 + 1
                    || t.plan != armed.prepared.plan
            })
        {
            return None;
        }
        Some(Self {
            armed,
            press,
            approved,
            next: 0,
        })
    }

    pub fn advance(&mut self, current: &ArmedRun, press: Id) -> Option<&RecipeTicket> {
        if current != &self.armed || press != self.press {
            self.revoke();
            return None;
        }
        let ticket = self.approved.get(self.next)?;
        self.next += 1;
        Some(ticket)
    }

    pub fn revoke(&mut self) {
        self.next = self.approved.len();
    }
}

#[derive(Clone, Copy, Debug, Eq, PartialEq, Hash)]
pub struct PointId {
    pub run: Id,
    pub ordinal: Id,
}

#[derive(Clone, Debug, Eq, PartialEq)]
pub struct RecipeTicket {
    pub origin: PointId,
    pub plan: Id,
    pub program_digest: [u8; 32],
    pub repeats: u32,
}

pub struct CapturedTake {
    pub binding: PreparedRun,
    pub recipe: RecipeTicket,
    pub first_frame: u64,
    pub frames: Id,
    pub channels: u8,
    pub samples: Box<[f32]>,
}

pub struct SignalSelection {
    pub recipe: RecipeTicket,
    pub segment_index: usize,
    pub locked: bool,
}

pub struct ObservedMetric {
    pub origin: PointId,
    pub value: Option<f64>,
    pub uncertainty: Option<(f64, f64)>,
    pub coherent: bool,
}

pub struct AutoSession {
    pub run: Id,
    pub recipes: Vec<RecipeTicket>,
}

pub struct ResultSnapshot {
    pub run: Id,
    pub revision: Id,
    pub points: Vec<ObservedMetric>,
}
