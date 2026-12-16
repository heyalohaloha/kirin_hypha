//! POST-only, non-RT. Copy only rows accepted since the last report.
//! The safety action, not a later selection, owns the capture context.
use super::{Advance, AutoSession, Cell, Export, Id, Observation, RunContext, Snapshot};
use crate::{
    measure_export::{valid_pair_identity, MAX_LOCAL_JSON_BYTES},
    measure_presentation::MeasureState as State,
};
use serde::Serialize;
use sha2::{Digest, Sha256};
use std::{collections::BTreeMap, fmt::Write};

#[derive(Default)]
pub struct Cursor {
    through: usize,
    planned: usize,
}

pub struct Part {
    context: RunContext,
    first: usize,
    planned: usize,
    added: Vec<Cell>,
    completed: BTreeMap<u32, Observation>,
    unavailable: BTreeMap<u32, String>,
    finished: bool,
}

impl Cursor {
    pub fn collect(&mut self, session: &AutoSession) -> Option<Part> {
        if session.cursor <= self.through || session.queue.len() > 16384 {
            return None;
        }
        let start = u32::try_from(self.through + 1).ok()?;
        let copy = Part {
            context: session.context.clone(),
            first: self.through,
            planned: self.planned,
            added: session.queue.get(self.planned..)?.to_vec(),
            completed: session
                .completed
                .range(start..)
                .map(|(&i, v)| (i, v.clone()))
                .collect(),
            unavailable: session
                .unavailable
                .range(start..)
                .map(|(&i, v)| (i, v.clone()))
                .collect(),
            finished: session.state == Advance::Complete,
        };
        self.through = session.cursor;
        self.planned = session.queue.len();
        Some(copy)
    }
}

#[derive(Serialize)]
pub struct Metric {
    pub name: &'static str,
    pub unit: &'static str,
    pub value: Option<f64>,
    pub spread: Option<f64>,
    pub range: Option<[f64; 2]>,
    pub basis: &'static str,
    pub state: State,
}

#[derive(Serialize)]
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
        })
    }
}

impl Journal {
    pub fn append(&mut self, mut p: Part, r: Receipt) -> Option<()> {
        let i = r.ordinal as usize;
        let total = p.planned.checked_add(p.added.len())?;
        let accounted = r.measured.checked_add(r.missing)? as usize;
        if self.finished
            || self.context != p.context
            || p.first != self.completed.len() + self.unavailable.len()
            || p.planned != self.plan.len()
            || total != r.total as usize
            || r.measured as usize != self.completed.len() + p.completed.len()
            || r.missing as usize != self.unavailable.len() + p.unavailable.len()
            || accounted > total
            || p.finished != (accounted == total)
            || p.finished != r.finished
            || r.session != self.context.run.get()
            || r.pair_epoch != self.context.pair_epoch.get()
            || i <= p.first
            || i > accounted
            || r.plan_id == 0
            || r.stage_run == 0
            || r.last_take == 0
            || r.digest == [0; 32]
            || r.lag_samples.is_empty()
            || r.lag_samples.iter().any(|lag| !lag.is_finite())
            || r.sweep_alignment_samples
                .is_some_and(|lag| !lag.is_finite())
            || r.metrics.iter().any(|m| {
                m.value.is_some_and(|x| !x.is_finite())
                    || m.spread.is_some_and(|x| !x.is_finite() || x < 0.)
                    || m.range
                        .is_some_and(|[a, b]| !a.is_finite() || !b.is_finite() || b < a)
                    || (m.state == State::Measured) != m.value.is_some()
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
                    if !reason.is_empty() && (k != r.ordinal || r.metrics.is_empty()) => {}
                _ => return None,
            }
        }
        self.plan.append(&mut p.added);
        self.completed.append(&mut p.completed);
        self.unavailable.append(&mut p.unavailable);
        self.finished = p.finished;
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
        if when == 0
            || name.len() > 1024
            || self.reports.is_empty()
            || curves
                .iter()
                .any(|line| !self.owns_curve(line.ordinal, line.plan_id, line.trial))
        {
            return None;
        }
        let common = Snapshot {
            schema: "hypha.auto.v2",
            context: &self.context,
            plan: &self.plan,
            completed: &self.completed,
            unavailable: &self.unavailable,
            stopped: !self.finished,
        };
        encode(common, name, when, &self.reports, curves)
    }
}

#[derive(Serialize)]
struct Product<'a> {
    #[serde(flatten)]
    capture: Snapshot<'a>,
    measured_at_unix_ms: Option<u64>,
    pair_name: &'a str,
    condition_name: &'static str,
    judgment: Option<String>,
    reports: &'a BTreeMap<u32, Receipt>,
    states: Vec<State>,
    curves: &'a [Curve],
}

fn word(s: State) -> &'static str {
    match s {
        State::Measured => "measured",
        State::Varying => "varying",
        State::History => "history",
        State::LowCoherence => "low_coherence",
        State::BelowFloor => "below_floor",
        State::OutOfRange => "out_of_range",
        State::Uncalibrated => "uncalibrated",
        State::DelayUnstable => "delay_unstable",
        State::NotMeasured => "not_measured",
        State::Changed => "changed",
    }
}
fn number(v: Option<f64>) -> String {
    v.map(|x| x.to_string()).unwrap_or_default()
}

pub(super) fn encode(
    s: Snapshot<'_>,
    name: &str,
    when: u64,
    reports: &BTreeMap<u32, Receipt>,
    curves: &[Curve],
) -> Option<Export> {
    let states = (1..=s.plan.len() as u32)
        .map(|i| {
            if let Some(o) = s.completed.get(&i) {
                o.history
                    .as_ref()
                    .map(|h| h.state)
                    .or_else(|| {
                        reports
                            .get(&i)
                            .and_then(|r| r.metrics.first())
                            .map(|m| m.state)
                    })
                    .unwrap_or(State::Measured)
            } else {
                State::NotMeasured
            }
        })
        .collect();
    let product = Product {
        capture: s,
        measured_at_unix_ms: Id::new(when).map(Id::get),
        pair_name: name,
        condition_name: "AUTO",
        judgment: None,
        reports,
        states,
        curves,
    };
    let json = serde_json::to_vec(&product).ok()?;
    if json.len() > MAX_LOCAL_JSON_BYTES {
        return None;
    }
    let s = &product.capture;
    let identity = format!(
        "hypha.auto.v2:{}:{}:{:x}",
        s.context.hypha_version,
        s.context.run,
        Sha256::digest(&json)
    );
    // User labels live in JSON only. Every CSV text field is a fixed code.
    let mut csv = String::from(concat!(
        "identity,ordinal,plan,frequency_hz,level_cdbfs,take,receipt,gain_db,state,metric,unit,",
        "value,spread,basis,curve,x,pre,post,delta,low,high,x_unit,delta_unit,row_hz\r\n"
    ));
    for (i, state) in product.states.iter().enumerate() {
        let k = i as u32 + 1;
        let Some(o) = s.completed.get(&k) else {
            let plan = reports
                .get(&k)
                .map(|r| r.plan_id.to_string())
                .unwrap_or_default();
            write!(
                csv,
                "{identity},{k},{plan},,,,,,not_measured,,,,,,,,,,,,,,,\r\n"
            )
            .ok()?;
            continue;
        };
        let p = &o.recipe;
        let lead = format!(
            "{identity},{k},{},{},{}",
            p.plan, p.actual_hz, p.level_cdbfs
        );
        let code = word(*state);
        if p.cell == Cell::Single(super::super::Family::Cpu) {
            for ((metric, unit), v) in [
                ("median", "ms"),
                ("p99", "ms"),
                ("median_budget", "percent"),
                ("p99_budget", "percent"),
                ("observations", "count"),
            ]
            .into_iter()
            .zip(&o.values)
            {
                write!(
                    csv,
                    "{lead},,,,{code},{metric},{unit},{v},,raw,,,,,,,,,,\r\n"
                )
                .ok()?;
            }
        } else {
            let noise = p.cell == Cell::Single(super::super::Family::NoiseFloor);
            let basis = if matches!(
                p.cell,
                Cell::Single(super::super::Family::Safety | super::super::Family::Sync)
            ) || noise
            {
                "raw"
            } else {
                "aligned"
            };
            for (j, (id, v)) in o.receipts.iter().zip(&o.values).enumerate() {
                let gain = number((!noise).then_some(*v));
                let category = if noise {
                    "quiet,dBFS"
                } else {
                    "capture_gain,dB"
                };
                write!(
                    csv,
                    "{lead},{},{id},{gain},{code},{category},{v},,{basis},,,,,,,,,,\r\n",
                    j + 1
                )
                .ok()?;
            }
        }
        if let Some(r) = reports.get(&k) {
            if r.limited_floor {
                write!(
                    csv,
                    "{lead},,,,verified_digital_zero,control,,,,,,,,,,,,,,\r\n"
                )
                .ok()?;
            }
            for m in &r.metrics {
                write!(
                    csv,
                    "{lead},,,,{},{},{},{},{},{},,,,,,{},{},,,\r\n",
                    word(m.state),
                    m.name,
                    m.unit,
                    number(m.value),
                    number(m.spread),
                    m.basis,
                    number(m.range.map(|v| v[0])),
                    number(m.range.map(|v| v[1]))
                )
                .ok()?;
            }
        }
    }
    for (i, c) in curves.iter().enumerate() {
        for b in &c.bins {
            write!(
                csv,
                "{identity},{},{},,,,,,{},plot,{},,,{},{},{},{},{},{},{},{},{},{},{}\r\n",
                c.ordinal,
                c.plan_id,
                word(b.state),
                c.unit,
                c.basis,
                i + 1,
                b.x,
                number(b.pre),
                number(b.post),
                number(b.delta),
                number(b.low),
                number(b.high),
                c.axis,
                c.delta_unit.as_deref().unwrap_or_default(),
                number(c.row)
            )
            .ok()?;
        }
        if csv.len() > MAX_LOCAL_JSON_BYTES {
            return None;
        }
    }
    if csv.len() > MAX_LOCAL_JSON_BYTES {
        return None;
    }
    Some(Export {
        json,
        csv,
        png_identity: ("Hypha-Result", identity),
    })
}
