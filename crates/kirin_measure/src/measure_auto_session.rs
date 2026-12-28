//! Non-RT AUTO scheduler: one owner ticket, one point; no permit or audio callback.
#[path = "measure_auto_refinement.rs"]
mod refinement;

use crate::{
    measure_auto_grid::{AutoGainGrid, GridGainTake},
    measure_export::{PlotPoint, Wrapper},
    measure_presentation::repeats::{RepeatObservation, RepeatPointScope, RepeatUnit},
    measure_purpose_plan::history::read_history_point,
    measure_result_owner::MeasureTicket,
};
use serde::Serialize;
use std::{
    collections::{BTreeMap, BTreeSet},
    num::NonZeroU64,
};
type Id = NonZeroU64;

#[path = "measure_auto_family.rs"]
mod family;
pub use family::Family;
#[derive(Clone, Copy, Debug, Eq, Ord, PartialEq, PartialOrd, Serialize)]
pub enum Cell {
    Single(Family),
    /// Sixth octaves from 20 Hz, centi-dBFS. Actual generated Hz is stored separately.
    Gain(u8, i16),
    Static(i16),
    HistoryGain(u8, i16),
    HistoryStatic(i16),
}
impl Cell {
    pub fn repeats(self) -> usize {
        match self {
            Self::HistoryGain(..) | Self::HistoryStatic(_) => 6,
            Self::Single(Family::Safety) => 1,
            _ => 3,
        }
    }
    /// Seconds in an ordinary coherent level probe. History keeps its own program.
    pub fn ordinary_level_dwell_seconds(self) -> u32 {
        match self {
            Self::Static(level) if level >= -1500 => 2,
            _ => 1,
        }
    }
    /// Collapse a run into logical recipe classes. Dispatch stays per point.
    fn family_key(self) -> Self {
        match self {
            Self::Gain(..) => Self::Gain(0, 0),
            Self::Static(_) => Self::Static(0),
            Self::HistoryGain(..) => Self::HistoryGain(0, 0),
            Self::HistoryStatic(_) => Self::HistoryStatic(0),
            single => single,
        }
    }
    fn level(self) -> Option<i16> {
        match self {
            Self::Gain(_, l)
            | Self::HistoryGain(_, l)
            | Self::Static(l)
            | Self::HistoryStatic(l) => Some(l),
            _ => None,
        }
    }
}

#[derive(Clone, Debug, PartialEq, Serialize)]
pub struct RunContext {
    #[serde(skip)]
    pub ticket: MeasureTicket,
    pub run: Id,
    pub pair_epoch: Id,
    pub project_hash: String,
    pub pre_instance_id: String,
    pub post_instance_id: String,
    pub os: String,
    pub daw_version: String,
    pub host: String,
    pub hypha_version: String,
    pub wrapper: Wrapper,
    pub sample_rate: u32,
    pub buffer_frames: u32,
    /// Samples per callback, only when the host does not run the device buffer.
    #[serde(skip_serializing_if = "Option::is_none")]
    pub block_frames: Option<u32>,
    pub calibration: Option<Id>,
    pub delay_samples: f64,
    #[serde(skip_serializing_if = "Vec::is_empty")] // only a continued file has it
    pub resumed_runs: Vec<bundle::file::resumed::ResumedRun>,
}
#[derive(Clone, Debug, PartialEq, Serialize)]
pub struct ResolvedRecipe {
    pub cell: Cell,
    pub plan: Id,
    pub seed: u64,
    pub channel: String,
    #[serde(skip)] // Internal measured route; older JSON readers reject any extra field.
    pub captured_channels: u8,
    pub waveform: String,
    pub frames: Id,
    pub actual_hz: f64,
    pub level_cdbfs: i16,
    pub program_digest: [u8; 32],
    /// History: same body, different two-second conditioning waveform.
    pub pink_history_digest: Option<[u8; 32]>,
    /// Exact immutable versioned definition including every segment, not UI labels.
    pub definition: Box<[u8]>,
}
#[derive(Clone, Copy, Debug, Eq, PartialEq, Serialize)]
pub struct PointId {
    pub run: Id,
    pub ordinal: u32,
}
#[derive(Clone, Debug, PartialEq)]
pub struct RecipeTicket {
    pub point: PointId,
    pub recipe: ResolvedRecipe,
}
#[derive(Clone, Copy, Debug, Serialize)]
pub struct CaptureProof {
    pub point: PointId,
    pub receipt: Id,
    pub plan: Id,
    pub digest: [u8; 32],
    pub first: i64,
    pub clock: Id,
    pub epoch: Id,
    pub frames: Id,
}
pub struct ObservedMetrics {
    pub owner: MeasureTicket,
    pub ticket: RecipeTicket,
    /// Sealed independent observations, never a count; history: 3 after silence, 3 after pink.
    /// Sent by the worker only after safety and analysis have independently accepted this chunk.
    pub qualified: bool,
    pub takes: Vec<GridGainTake>,
    pub evidence: Vec<CaptureProof>,
}
#[derive(Debug, Clone, Serialize)]
pub struct Observation {
    pub recipe: ResolvedRecipe,
    pub receipts: Vec<Id>,
    pub evidence: Vec<CaptureProof>,
    pub values: Vec<f64>,
    pub history: Option<PlotPoint>,
}
impl Observation {
    fn median(&self) -> f64 {
        let mut values = self.values.clone();
        values.sort_by(f64::total_cmp);
        values[values.len() / 2]
    }
}
#[derive(Clone, Debug, Serialize)]
pub struct SignalSelection {
    pub context: RunContext,
    pub point: PointId,
    pub recipe: ResolvedRecipe,
    pub locked: bool,
}

#[derive(Debug, Copy, Clone, PartialEq, Eq)]
pub enum Advance {
    Rejected,
    More,
    Complete,
    Stopped,
}
#[derive(Clone)]
pub struct AutoSession {
    context: RunContext,
    plan: AutoPlan,
    queue: Vec<Cell>,
    classes: BTreeSet<Cell>,
    cursor: usize,
    inflight: Option<RecipeTicket>,
    grid: AutoGainGrid,
    last_span: Option<(Id, Id, i64)>,
    consumed: BTreeSet<Id>,
    completed: BTreeMap<u32, Observation>,
    unavailable: BTreeMap<u32, String>,
    refined: bool,
    state: Advance,
    trial_floor: usize, // first ordinal the latest trial measures
}
pub fn begin_auto(context: RunContext, plan: AutoPlan) -> Option<AutoSession> {
    if context.host.trim().is_empty()
        || context.hypha_version.is_empty()
        || !context
            .hypha_version
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || b".-+".contains(&b))
        || !(8000..=384000).contains(&context.sample_rate)
        || context.buffer_frames == 0
        || !context.delay_samples.is_finite()
    {
        return None;
    }
    Some(AutoSession {
        queue: refinement::initial(plan, context.calibration.is_some()),
        plan,
        classes: BTreeSet::new(),
        grid: AutoGainGrid::new(context.ticket),
        context,
        cursor: 0,
        inflight: None,
        last_span: None,
        consumed: BTreeSet::new(),
        completed: BTreeMap::new(),
        unavailable: BTreeMap::new(),
        // Quick never adds points after its fixed list.
        refined: plan == AutoPlan::Quick,
        state: Advance::More,
        trial_floor: 1,
    })
}
#[path = "measure_auto_estimate.rs"]
pub mod estimate;
pub use estimate::AutoPlan;
#[path = "measure_auto_resume_groups.rs"]
mod resume_groups;
#[path = "measure_auto_silence.rs"]
mod silence;
impl AutoSession {
    pub fn counts(&self) -> (usize, usize) {
        (self.completed.len(), self.queue.len())
    }
    pub fn state(&self) -> Advance {
        self.state
    }
    pub fn next_cell(&self) -> Option<Cell> {
        (self.state == Advance::More && self.inflight.is_none())
            .then(|| self.queue.get(self.cursor).copied())
            .flatten()
    }
    /// Prepare one finite chunk within an existing logical recipe family. Never call begin here.
    pub fn next_recipe(&mut self, recipe: ResolvedRecipe) -> Option<RecipeTicket> {
        let cell = self.next_cell()?;
        let rate = u64::from(self.context.sample_rate);
        let body_frames = match cell {
            Cell::Single(Family::Sync) => Some(4096),
            Cell::Single(Family::Sweep) => Some(1 << 17),
            Cell::Single(Family::Pink) => Some(rate * 4),
            _ => None,
        };
        if recipe.cell != cell
            || body_frames.is_some_and(|n| recipe.frames.get() != n)
            || (cell == Cell::Single(Family::Sweep) && recipe.level_cdbfs != -1800)
            || recipe.definition.is_empty()
            || recipe.definition.len() > 4096
            || recipe.pink_history_digest.is_some()
                != matches!(cell, Cell::HistoryGain(..) | Cell::HistoryStatic(_))
            || recipe
                .pink_history_digest
                .is_some_and(|v| v == [0; 32] || v == recipe.program_digest)
            || recipe.program_digest == [0; 32]
            || recipe.waveform.is_empty()
            || recipe.channel.is_empty()
            || !recipe.actual_hz.is_finite()
            || recipe.actual_hz < 0.
            || recipe.actual_hz >= f64::from(self.context.sample_rate) / 2.
            || !(-12000..=0).contains(&recipe.level_cdbfs)
            || cell
                .level()
                .is_some_and(|l| l != recipe.level_cdbfs || recipe.actual_hz <= 0.)
        {
            return None;
        }
        if let Cell::Gain(x, _) | Cell::HistoryGain(x, _) = cell {
            // Coherent FFT rounding is allowed, not a different grid position.
            let centre = (20. * 2_f64.powf(f64::from(x) / 6.)).min(20000.);
            if (recipe.actual_hz / centre).log2().abs() >= 1. / 12. {
                return None;
            }
        }
        if !self.classes.contains(&cell.family_key())
            && self.classes.len() >= super::recipe_ledger::MAX_RECIPES
        {
            return None;
        }
        self.classes.insert(cell.family_key());
        let point = PointId {
            run: self.context.run,
            ordinal: u32::try_from(self.cursor + 1).ok()?,
        };
        let ticket = RecipeTicket { point, recipe };
        self.inflight = Some(ticket.clone());
        Some(ticket)
    }
    pub fn accept(&mut self, result: ObservedMetrics) -> Advance {
        let t = &result.ticket;
        if self.state != Advance::More
            || result.owner != self.context.ticket
            || self.inflight.as_ref() != Some(t)
            || result.takes.len() != t.recipe.cell.repeats()
            || result.evidence.len() != result.takes.len()
        {
            return Advance::Rejected;
        }
        if !result.qualified {
            return self.stop();
        }
        let mut span = self.last_span;
        for (i, (proof, take)) in result.evidence.iter().zip(&result.takes).enumerate() {
            let expected = if i < 3 {
                Some(t.recipe.program_digest)
            } else {
                t.recipe.pink_history_digest
            };
            if proof.point != t.point
                || proof.plan != t.recipe.plan
                || Some(proof.digest) != expected
                || proof.receipt != take.receipt
                || proof.frames != t.recipe.frames
                || span.is_some_and(|(clock, epoch, end)| {
                    clock != proof.clock || epoch != proof.epoch || end > proof.first
                })
            {
                return Advance::Rejected;
            }
            let Some(end) = i64::try_from(proof.frames.get())
                .ok()
                .and_then(|f| proof.first.checked_add(f))
            else {
                return Advance::Rejected;
            };
            span = Some((proof.clock, proof.epoch, end));
        }
        let mut seen = BTreeSet::new();
        for v in &result.takes {
            if !v.gain_db.is_finite()
                || self.consumed.contains(&v.receipt)
                || !seen.insert(v.receipt)
            {
                return Advance::Rejected;
            }
        }
        let mut range = (f64::INFINITY, f64::NEG_INFINITY);
        for v in &result.takes {
            range = (range.0.min(v.gain_db), range.1.max(v.gain_db));
        }
        if !(range.1 - range.0).is_finite() {
            return Advance::Rejected;
        }
        let mut history = None;
        match t.recipe.cell {
            Cell::Gain(x, y) if x % 2 == 0 && (y + 6000) % 600 == 0 => {
                let Ok(takes) = result.takes.as_slice().try_into() else {
                    return Advance::Rejected;
                };
                if !self.grid.observe(
                    self.context.ticket,
                    usize::from(x / 2),
                    ((y + 6000) / 600) as usize,
                    takes,
                ) {
                    return Advance::Rejected;
                }
            }
            Cell::HistoryStatic(_) | Cell::HistoryGain(..) => {
                let scope = RepeatPointScope {
                    comparison_epoch: t.recipe.plan.get(),
                    sample_rate_hz: self.context.sample_rate,
                    frequency_hz: t.recipe.actual_hz,
                    unit: RepeatUnit::AmplitudeDb,
                };
                let observation = |index: usize| RepeatObservation {
                    scope,
                    capture_epoch: result.takes[index].receipt.get(),
                    value: Some(result.takes[index].gain_db),
                };
                let Ok(point) = read_history_point(
                    [observation(0), observation(1), observation(2)],
                    [observation(3), observation(4), observation(5)],
                ) else {
                    return Advance::Rejected;
                };
                history = Some(point);
            }
            _ => {}
        }
        self.last_span = span;
        self.consumed.extend(seen);
        self.completed.insert(
            t.point.ordinal,
            Observation {
                recipe: t.recipe.clone(),
                evidence: result.evidence,
                receipts: result.takes.iter().map(|v| v.receipt).collect(),
                values: result.takes.iter().map(|v| v.gain_db).collect(),
                history,
            },
        );
        self.advance()
    }
    /// No recipe was produced, e.g. an out-of-band point at a low host sample rate.
    /// This is a missing point, never a witnessed take or a reason to re-issue a permit.
    pub fn unavailable_before_prepare(&mut self, cell: Cell, reason: String) -> Advance {
        if self.next_cell() != Some(cell) || reason.trim().is_empty() {
            return Advance::Rejected;
        }
        if matches!(cell, Cell::Single(Family::Safety | Family::Sync)) {
            return self.stop();
        }
        self.unavailable.insert((self.cursor + 1) as u32, reason);
        self.advance()
    }
    pub fn hardware_status(&self) -> Option<&'static str> {
        self.context.calibration.is_none().then_some("UNCALIBRATED")
    }
    pub fn observation(&self, point: PointId) -> Option<&Observation> {
        if point.run != self.context.run {
            return None;
        }
        self.completed.get(&point.ordinal)
    }
    /// An unsupported optional point has a reason but is never a result.
    pub fn unavailable(&mut self, ticket: &RecipeTicket, reason: String) -> Advance {
        if self.inflight.as_ref() != Some(ticket) || reason.trim().is_empty() {
            return Advance::Rejected;
        }
        if matches!(
            ticket.recipe.cell,
            Cell::Single(Family::Safety | Family::Sync)
        ) {
            return self.stop();
        }
        self.unavailable.insert(ticket.point.ordinal, reason);
        self.advance()
    }
    fn advance(&mut self) -> Advance {
        self.inflight = None;
        self.cursor += 1;
        if self.cursor == self.queue.len() && !self.refined {
            let Some(extra) =
                refinement::follow_up(&self.grid, self.context.ticket, &self.completed)
            else {
                return self.stop();
            };
            self.refined = true;
            self.queue
                .extend(estimate::within_limit(self.plan, &self.queue, extra));
        }
        self.skip_unmixable();
        if self.cursor == self.queue.len() {
            self.state = Advance::Complete;
        }
        self.state
    }
    pub fn stop(&mut self) -> Advance {
        self.inflight = None;
        if self.state == Advance::More {
            self.state = Advance::Stopped;
        }
        self.state
    }
    pub fn accepted_history(&self, point: PointId) -> Option<&PlotPoint> {
        if point.run != self.context.run {
            return None;
        }
        self.completed.get(&point.ordinal)?.history.as_ref()
    }
    pub fn select(&self, point: PointId) -> Option<SignalSelection> {
        if point.run != self.context.run {
            return None;
        }
        let result = self.completed.get(&point.ordinal)?;
        if matches!(
            result.recipe.cell,
            Cell::Single(Family::Safety | Family::Sync | Family::Cpu)
        ) {
            return None;
        }
        Some(SignalSelection {
            context: self.context.clone(),
            point,
            recipe: result.recipe.clone(),
            locked: true,
        })
    }
    /// Only resolves the immutable plan; the worker must obtain fresh permission to play it.
    pub fn remeasure(&self, selection: &SignalSelection) -> Option<ResolvedRecipe> {
        let original = self.select(selection.point)?;
        (selection.locked
            && original.recipe == selection.recipe
            && original.context == selection.context)
            .then_some(original.recipe)
    }
}

#[path = "measure_result_bundle.rs"]
pub mod bundle;
