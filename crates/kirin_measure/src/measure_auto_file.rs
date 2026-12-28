//! POST-only, non-RT. Copy only rows accepted since the last report.
//! The safety action, not a later selection, owns the capture context.
use super::{Advance, AutoSession, Cell, Export, Id, Observation, RunContext, Snapshot};
use crate::{
    measure_export::{valid_pair_identity, MAX_LOCAL_JSON_BYTES},
    measure_presentation::MeasureState as State,
};
use serde::Serialize;
#[path = "measure_auto_derived_curves.rs"]
mod derived_curves;
#[path = "measure_auto_file_resumed.rs"]
pub mod resumed;
use resumed::{number, word};
use sha2::{Digest, Sha256};
use std::{borrow::Cow, collections::BTreeMap, fmt::Write};
include!("measure_auto_file_cursor.rs");

pub struct Part {
    context: RunContext,
    first: usize,
    planned: usize,
    added: Vec<Cell>,
    completed: BTreeMap<u32, Observation>,
    unavailable: BTreeMap<u32, String>,
    finished: bool,
    derived: Vec<Curve>,
    trial_run: u64,
}

include!("measure_auto_file_end.rs");

#[derive(Clone, Serialize)]
pub struct Metric {
    pub name: &'static str,
    pub unit: &'static str,
    pub value: Option<f64>,
    pub spread: Option<f64>,
    pub range: Option<[f64; 2]>,
    pub basis: &'static str,
    pub state: State,
}

#[derive(Clone, Serialize)]
pub struct Receipt {
    pub session: u64,
    pub ordinal: u32,
    pub plan_id: u64,
    pub pair_epoch: u64,
    pub stage_run: u64,
    pub last_take: u64,
    pub digest: [u8; 32],
    pub measured: u32,
    pub missing: u32,
    pub total: u32,
    pub finished: bool,
    pub kind: u32,
    pub qualifier: u32,
    #[serde(rename = "control_state", serialize_with = "control_state")]
    pub limited_floor: bool,
    // Exact pilot observations in take order, not a derived sample count.
    pub lag_samples: Vec<f64>,
    pub sweep_alignment_samples: Option<f64>,
    pub metrics: Vec<Metric>,
}

// This independent control was an upper bound used only for admission,
// not an estimate of either channel's noise and never a measured zero.
fn control_state<S: serde::Serializer>(limited: &bool, s: S) -> Result<S::Ok, S::Error> {
    limited.then_some("verified_digital_zero").serialize(s)
}

#[derive(Serialize)]
pub struct Bin {
    pub x: f64,
    pub pre: Option<f64>,
    pub post: Option<f64>,
    pub delta: Option<f64>,
    pub low: Option<f64>,
    pub high: Option<f64>,
    pub state: State,
    pub reason: String,
}

include!("measure_auto_bin_proof.rs");

#[derive(Serialize)]
pub struct Curve {
    pub row: Option<f64>,
    pub ordinal: u32,
    pub plan_id: u64,
    pub trial: u64,
    pub reference: String,
    pub band: String,
    pub unit: String,
    pub delta_unit: Option<String>,
    pub axis: &'static str,
    pub basis: &'static str,
    pub bins: Vec<Bin>,
}

pub struct Journal {
    context: RunContext,
    plan: Vec<Cell>,
    completed: BTreeMap<u32, Observation>,
    unavailable: BTreeMap<u32, String>,
    reports: BTreeMap<u32, Receipt>,
    finished: bool,
    derived: Vec<Curve>,
    measured_in: BTreeMap<u32, Id>, // items a later trial measured
    end: Option<EndNote>,
}

impl Part {
    pub fn begin(&self) -> Option<Journal> {
        let c = &self.context;
        if self.first != 0
            || !valid_pair_identity(&c.project_hash, &c.pre_instance_id, &c.post_instance_id)
            || c.os.is_empty()
            || c.daw_version.is_empty()
        {
            return None;
        }
        Some(Journal {
            context: c.clone(),
            plan: Vec::new(),
            completed: BTreeMap::new(),
            unavailable: BTreeMap::new(),
            reports: BTreeMap::new(),
            finished: false,
            derived: Vec::new(),
            measured_in: BTreeMap::new(),
            end: None,
        })
    }
}

impl Journal {
    pub fn append(&mut self, mut p: Part, r: Receipt) -> Option<()> {
        let i = r.ordinal as usize;
        let total = p.planned.checked_add(p.added.len())?;
        let accounted = r.measured.checked_add(r.missing)? as usize;
        let (rewinding, measured, missing, planned, context) = self.proposed_prefix(&p);
        if (self.finished && !rewinding)
            || context != &p.context
            || p.first != measured + missing
            || p.planned != planned
            || total != r.total as usize
            || r.measured as usize != measured + p.completed.len()
            || r.missing as usize != missing + p.unavailable.len()
            || accounted > total
            || p.finished != (accounted == total)
            || p.finished != r.finished
            || r.session != context.run.get()
            || r.pair_epoch != context.pair_epoch.get()
            || i <= p.first
            || i > accounted
            || r.plan_id == 0
            || r.stage_run == 0
            || r.last_take == 0
            || r.digest == [0; 32]
            // An item that could not be read has no observation to keep.
            || (r.lag_samples.is_empty() && !p.unavailable.contains_key(&r.ordinal))
            || r.lag_samples.iter().any(|lag| !lag.is_finite())
            || r.sweep_alignment_samples
                .is_some_and(|lag| !lag.is_finite())
            || r.metrics.iter().any(|m| {
                m.value.is_some_and(|x| !x.is_finite())
                    || m.spread.is_some_and(|x| !x.is_finite() || x < 0.)
                    || m.range
                        .is_some_and(|[a, b]| !a.is_finite() || !b.is_finite() || b < a)
                    || (m.state == State::Measured) != m.value.is_some()
                    || (m.name == "unsettled_input_range" &&
                        p.unavailable.get(&r.ordinal).and_then(|why| unsettled_range(&r, why)).is_none())
            })
        {
            return None;
        }
        for n in p.first..accounted {
            let k = (n + 1) as u32;
            let cell = if n < p.planned {
                self.plan[n]
            } else {
                p.added[n - p.planned]
            };
            match (p.completed.get(&k), p.unavailable.get(&k)) {
                (Some(o), None)
                    if o.recipe.cell == cell
                        && (k != r.ordinal || o.receipts.len() == r.lag_samples.len())
                        && o.recipe.plan.get() == r.plan_id
                        && (k != r.ordinal
                            || (o.recipe.program_digest == r.digest
                                && o.receipts.last().map(|id| id.get()) == Some(r.last_take))) => {}
                (None, Some(reason))
                    if !reason.is_empty()
                        && (k != r.ordinal
                            || r.metrics.is_empty()
                            || unsettled_range(&r, reason).is_some()) => {}
                _ => return None,
            }
        }
        self.rewind(&p); // all proposed replacement rows and receipt checks succeeded
        self.end = None; // the list went on
        self.note_trial(p.trial_run, p.first, accounted);
        self.plan.append(&mut p.added);
        self.completed.append(&mut p.completed);
        self.unavailable.append(&mut p.unavailable);
        self.finished = p.finished;
        self.append_derived(&r, p.derived);
        self.reports.insert(r.ordinal, r);
        Some(())
    }

    pub fn can_present(&self, run: u64, stopped: bool) -> bool {
        self.context.run.get() == run && !self.reports.is_empty() && self.finished != stopped
    }

    pub fn owns_curve(&self, ordinal: u32, plan: u64, trial: u64) -> bool {
        self.completed.get(&ordinal).is_some_and(|o| {
            o.recipe.plan.get() == plan
                && o.evidence.last().is_some_and(|e| e.receipt.get() == trial)
        })
    }

    pub fn export(&self, name: &str, when: u64, curves: &[Curve]) -> Option<Export> {
        self.export_with_added(name, when, curves, &[])
    }

    /// `added` is saved beside `curves`, never among them.
    pub fn export_with_added(
        &self,
        name: &str,
        when: u64,
        curves: &[Curve],
        added: &[Curve],
    ) -> Option<Export> {
        // Kirin OS reads this timestamp as a JSON Number, not one of the textual run IDs.
        if !(1..=crate::measure_export::OS_JSON_EXACT_INTEGER).contains(&when)
            || name.len() > 1024
            || self.reports.is_empty()
            || self
                .completed
                .values()
                .flat_map(|point| &point.evidence)
                .any(|edge| {
                    edge.first.unsigned_abs() > crate::measure_export::OS_JSON_EXACT_INTEGER
                })
            || curves.iter().chain(added).any(|line| {
                // A serialized null coordinate or unsupported axis makes the whole
                // AUTO result unreadable in Kirin OS. Keep missing values as None.
                !self.owns_curve(line.ordinal, line.plan_id, line.trial)
                    || !matches!(
                        line.axis,
                        "Hz" | "ms" | "dBFS" | "sample" | "block" | "index"
                    )
                    || line.row.is_some_and(|n| !n.is_finite())
                    || line.bins.iter().any(|b| !b.proof_consistent())
            })
        {
            return None;
        }
        let common = || Snapshot {
            schema: "hypha.auto.v2",
            context: &self.context,
            plan: &self.plan,
            completed: &self.completed,
            unavailable: &self.unavailable,
            stopped: !self.finished,
            end: self.end.as_ref().filter(|_| !self.finished),
        };
        self.encode_derived(common, name, when, curves, added)
    }
}

include!("measure_auto_file_encoding_helpers.rs");
#[path = "measure_auto_file_added.rs"]
mod added_save;
#[path = "measure_auto_file_channels.rs"]
mod channels;
#[cfg(test)]
#[path = "measure_auto_file_csv_tests.rs"]
mod csv_tests;

include!("measure_auto_file_encode.rs");

// Only the already displayed static-gap range is physical evidence for
// this unavailable ordinal. No scalar and no other unavailable metric.
fn unsettled_range(r: &Receipt, reason: &str) -> Option<[f64; 2]> {
    if r.kind != 18 || r.qualifier != 1 || reason != "UNSETTLED" {
        return None;
    }
    let [m] = r.metrics.as_slice() else {
        return None;
    };
    let [low, high] = m.range?;
    (m.name == "unsettled_input_range"
        && m.unit == "dBFS"
        && m.state == State::NotMeasured
        && m.value.is_none()
        && m.spread.is_none()
        && m.basis == "unsettled"
        && low.is_finite()
        && high.is_finite()
        && low <= high)
        .then_some([low, high])
}

#[cfg(test)]
#[path = "measure_auto_file_locale_tests.rs"]
mod locale_tests;

#[cfg(test)]
#[path = "measure_auto_proof_tests.rs"]
mod proof_tests;
