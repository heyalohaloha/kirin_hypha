//! Internal AUTO recipe ledger. Each recipe keeps its own v1 plan and accepted result.
//! This is not a merged MeasureDocument format, signal producer, or host permission.
use super::{AutoItem, AUTO_ORDER};
use crate::measure_export::{
    render_evidence, valid_capture_plan, valid_pair_identity, MeasureDocument, PlotEvidence,
    SignalKind,
};
use crate::measure_presentation::{Mark, MeasureState};
use crate::measure_probe_signal::RESPONSE_FRAMES;
use crate::measure_result_owner::{
    adapter::{MeasureResultAdapter, RunFailure, RunProgress, RunState},
    MeasureRunContext, MeasureTicket,
};
use std::num::NonZeroU32;

pub(super) const MAX_RECIPES: usize = 64;
// Keep the full single-sweep grids for PRE, POST, difference, phase, and
// delay in addition to the original budget for independent small recipes.
// These are raw measurements, not the smaller display-grid approximation.
const RESPONSE_GRID_POINTS: usize = RESPONSE_FRAMES as usize / 2 + 1;
const MAX_RETAINED_POINTS: usize = 5 * (RESPONSE_GRID_POINTS + 1) + 16_384;

pub struct AutoRecipe {
    pub item: AutoItem,
    pub context: MeasureRunContext,
    /// Counting grid resolved by the individual, already qualified recipe.
    pub planned: NonZeroU32,
}

impl AutoRecipe {
    /// Supplemental L02 evidence to request for this planned recipe, never a
    /// claim that its capture contains the required window or a measured row.
    /// Recipes with no qualified stimulus/control mapping stay unbound.
    pub fn low_band_requirements(
        &self,
    ) -> impl Iterator<Item = super::low_band_plan::LowBandRequirement> {
        super::low_band_plan::matched_requirements(self.item, self.context.plan.signal)
    }

    fn covers(&self, item: AutoItem) -> bool {
        self.item == item
            || (self.item == AutoItem::FrequencyLevel
                && self.context.plan.signal == Some(SignalKind::Sweep)
                && item == AutoItem::PhaseAndGroupDelay)
    }
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct AutoDispatch {
    pub item: AutoItem,
    pub index: usize,
    /// Issued by the existing owner only. Dispatch does not start capture.
    pub ticket: MeasureTicket,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum AutoRecipeState {
    NotPrepared,
    Uncalibrated,
    Planned,
    Running,
    Accepted,
    Partial,
    Unavailable,
    NotRetained,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum AutoLedgerError {
    EmptyOrOversized,
    Misordered,
    InvalidContext,
    DuplicateRecipe,
    OwnerBusy,
    OwnerChanged,
    InvalidProgress,
    ResultUnavailable,
}

/// Accounting only; evaluated points can include legitimately missing or
/// below-floor results. Accepted measurement values remain in the receipts.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct AutoLedgerProgress {
    pub planned: u64,
    pub evaluated: u64,
    /// The recipe ended without accounting for these points.
    pub ended_without_observation: u64,
    /// Never dispatched because the run closed between or during recipes.
    pub not_started_on_stop: u64,
    /// Can still be evaluated by this open run.
    pub remaining: u64,
}

pub struct AutoAcceptedReceipt {
    pub dispatch: AutoDispatch,
    pub partial: bool,
    pub document: MeasureDocument,
}

struct Active {
    dispatch: AutoDispatch,
    progress: RunProgress,
}

pub struct AutoRecipeLedger {
    recipes: Vec<AutoRecipe>,
    receipts: Vec<AutoAcceptedReceipt>,
    unretained: Vec<AutoDispatch>,
    active: Option<Active>,
    next: usize,
    closed: bool,
    last_owner_result: Option<RunState>,
    retained_points: usize,
    finished_evaluated: u64,
    finished_planned: u64,
    unavailable: [bool; AUTO_ORDER.len()],
}

impl AutoRecipeLedger {
    /// Hardware is intentionally not admitted at this boundary: a textual
    /// calibration ID is not a verified same-path hardware baseline.
    pub fn prepare_without_hardware(recipes: Vec<AutoRecipe>) -> Result<Self, AutoLedgerError> {
        if recipes.is_empty() || recipes.len() > MAX_RECIPES {
            return Err(AutoLedgerError::EmptyOrOversized);
        }
        let reference = &recipes[0].context;
        let mut plan_keys = Vec::with_capacity(recipes.len());
        let mut prior = None;
        for recipe in &recipes {
            let context = &recipe.context;
            if prior.is_some_and(|prior| (recipe.item as usize) < prior) {
                return Err(AutoLedgerError::Misordered);
            }
            prior = Some(recipe.item as usize);
            if recipe.item == AutoItem::Hardware
                || context.plan.calibration_id.is_some()
                || !same_environment(reference, context)
                || !valid_pair_identity(
                    &context.project_hash,
                    &context.pre_instance_id,
                    &context.post_instance_id,
                )
                || !valid_capture_plan(
                    context.source,
                    &context.plan,
                    context.sample_rate_hz,
                    context.buffer_frames,
                )
            {
                return Err(AutoLedgerError::InvalidContext);
            }
            let mut canonical = context.plan.clone();
            canonical.id.clear();
            // One exact stimulus is run once. Family projections may follow
            // the same receipt, not duplicate the stimulus under another label.
            let key = (context.source, canonical);
            if plan_keys.contains(&key) {
                return Err(AutoLedgerError::DuplicateRecipe);
            }
            plan_keys.push(key);
        }
        Ok(Self {
            recipes,
            receipts: Vec::new(),
            unretained: Vec::new(),
            active: None,
            next: 0,
            closed: false,
            last_owner_result: None,
            retained_points: 0,
            finished_evaluated: 0,
            finished_planned: 0,
            unavailable: [false; AUTO_ORDER.len()],
        })
    }

    pub fn start_next(
        &mut self,
        adapter: &mut MeasureResultAdapter,
    ) -> Result<Option<AutoDispatch>, AutoLedgerError> {
        if self.closed || self.next == self.recipes.len() {
            return Ok(None);
        }
        let state = adapter.state();
        if self.active.is_some() || matches!(state, RunState::Pending(_) | RunState::Stopping(_)) {
            return Err(AutoLedgerError::OwnerBusy);
        }
        if self.last_owner_result.is_some_and(|last| last != state) {
            return Err(AutoLedgerError::OwnerChanged);
        }
        let item = &self.recipes[self.next];
        let ticket = adapter
            .begin(item.context.clone())
            .ok_or(AutoLedgerError::InvalidContext)?;
        let dispatch = AutoDispatch {
            ticket,
            item: item.item,
            index: self.next,
        };
        self.active = Some(Active {
            dispatch,
            progress: RunProgress {
                evaluated: 0,
                planned: item.planned.get(),
            },
        });
        Ok(Some(dispatch))
    }

    /// Copy only the adapter's count for this active recipe. Completing a
    /// document doesn't turn an unreported evaluated count into its denominator.
    pub fn observe_progress(
        &mut self,
        adapter: &MeasureResultAdapter,
    ) -> Result<(), AutoLedgerError> {
        let Some(active) = self.active.as_mut() else {
            return Ok(());
        };
        if !matches!(adapter.state(), RunState::Pending(t) | RunState::Stopping(t)
            if t == active.dispatch.ticket)
        {
            return Err(AutoLedgerError::OwnerChanged);
        }
        let Some(progress) = adapter.progress_for(active.dispatch.ticket) else {
            return Ok(());
        };
        if progress.evaluated < active.progress.evaluated
            || progress.planned < active.progress.planned
            || progress.evaluated > progress.planned
        {
            return Err(AutoLedgerError::InvalidProgress);
        }
        active.progress = progress;
        Ok(())
    }

    /// Keep the adapter-accepted per-recipe document without altering READY/
    /// PARTIAL or combining distinct v1 plans. Files and display remain separate.
    pub fn collect_terminal(
        &mut self,
        adapter: &MeasureResultAdapter,
    ) -> Result<bool, AutoLedgerError> {
        let Some(active) = self.active.as_ref() else {
            return Ok(false);
        };
        let ticket = active.dispatch.ticket;
        let state = adapter.state();
        let (accepted, partial, closing) = match state {
            RunState::Pending(t) | RunState::Stopping(t) if t == ticket => return Ok(false),
            RunState::Ready(t) if t == ticket => (true, false, false),
            RunState::Partial(t) if t == ticket => (true, true, true),
            RunState::Cancelled(t) if t == ticket => (false, false, true),
            RunState::Failed(t, RunFailure::SourceUnavailable | RunFailure::AnalysisFailed)
                if t == ticket =>
            {
                (false, false, false)
            }
            _ => return Err(AutoLedgerError::OwnerChanged),
        };
        let progress = adapter.progress_for(ticket).unwrap_or(active.progress);
        if progress.evaluated < active.progress.evaluated
            || progress.planned < active.progress.planned
            || progress.evaluated > progress.planned
        {
            return Err(AutoLedgerError::InvalidProgress);
        }
        if accepted {
            let result = adapter
                .current_result()
                .ok_or(AutoLedgerError::ResultUnavailable)?;
            let document = result.document();
            let plan = &self.recipes[active.dispatch.index].context;
            if !plan.same_capture(document) {
                return Err(AutoLedgerError::OwnerChanged);
            }
            let within_budget = document
                .results
                .iter()
                .try_fold(self.retained_points, |count, row| {
                    count.checked_add(row.curve.len())?.checked_add(1)
                })
                .filter(|n| *n <= MAX_RETAINED_POINTS);
            if let Some(all) = within_budget {
                self.receipts.push(AutoAcceptedReceipt {
                    dispatch: active.dispatch,
                    partial,
                    document: document.clone(),
                });
                self.retained_points = all;
            } else {
                // Keep already accepted ledger documents and record an explicit
                // retention failure. The active adapter still owns this document;
                // this optional ledger never stalls the independent next recipe.
                self.unretained.push(active.dispatch);
            }
        } else {
            for item in AUTO_ORDER {
                if self.recipes[active.dispatch.index].covers(item) {
                    self.unavailable[item as usize] = true;
                }
            }
        }
        self.finished_evaluated += u64::from(progress.evaluated);
        self.finished_planned += u64::from(progress.planned);
        self.active = None;
        self.next += 1;
        self.last_owner_result = Some(state);
        self.closed |= closing;
        Ok(true)
    }

    /// Caller dispatches an actual stop separately while the owner is running.
    /// Between recipes, closing keeps all already accepted documents.
    pub fn close_between_recipes(&mut self) -> bool {
        if self.active.is_some() || self.closed {
            return false;
        }
        self.closed = true;
        true
    }

    pub fn receipts(&self) -> &[AutoAcceptedReceipt] {
        &self.receipts
    }

    pub fn unretained(&self) -> &[AutoDispatch] {
        &self.unretained
    }

    pub fn totals(&self) -> (u64, u64) {
        let progress = self.progress();
        (progress.evaluated, progress.planned)
    }

    pub fn progress(&self) -> AutoLedgerProgress {
        let queued_from = self.next + usize::from(self.active.is_some());
        let queued = self.recipes[queued_from..]
            .iter()
            .fold(0_u64, |sum, r| sum + u64::from(r.planned.get()));
        let (active_evaluated, active_planned) = self.active.as_ref().map_or((0, 0), |a| {
            (
                u64::from(a.progress.evaluated),
                u64::from(a.progress.planned),
            )
        });
        // Both subtractions are constrained by the same-ticket progress
        // checks before commit. At most 64 u32 plans can enter this ledger.
        AutoLedgerProgress {
            planned: self.finished_planned + queued + active_planned,
            evaluated: self.finished_evaluated + active_evaluated,
            ended_without_observation: self.finished_planned - self.finished_evaluated,
            not_started_on_stop: if self.closed { queued } else { 0 },
            remaining: active_planned - active_evaluated + if self.closed { 0 } else { queued },
        }
    }

    pub fn item_state(&self, item: AutoItem) -> AutoRecipeState {
        if item == AutoItem::Hardware {
            return AutoRecipeState::Uncalibrated;
        }
        let covers = |dispatch: AutoDispatch| self.recipes[dispatch.index].covers(item);
        let candidates = item.metadata().candidate_metrics;
        let has_metric = |r: &AutoAcceptedReceipt, spec: &super::AutoMetricMetadata| {
            covers(r.dispatch)
                && r.document.results.iter().any(|row| {
                    row.id.as_str() == spec.id
                        && row.unit.as_str() == spec.unit.v1_spelling()
                        && (has_display_evidence(row.state, row.value, row.evidence)
                            || row.curve.iter().any(|point| {
                                has_display_evidence(point.state, point.value, point.evidence)
                            }))
                })
        };
        let has_facts = |r: &AutoAcceptedReceipt| candidates.iter().any(|spec| has_metric(r, spec));
        if self.active.as_ref().is_some_and(|a| covers(a.dispatch)) {
            return AutoRecipeState::Running;
        }
        if self.receipts.iter().any(|r| r.partial && has_facts(r)) {
            return AutoRecipeState::Partial;
        }
        let pending = self.recipes[self.next..].iter().any(|r| r.covers(item));
        let accepted = self.receipts.iter().any(&has_facts);
        let unavailable = self.unavailable[item as usize]
            || self
                .receipts
                .iter()
                .any(|r| covers(r.dispatch) && !has_facts(r));
        let unretained = self.unretained.iter().copied().any(covers);
        if accepted {
            // A phase result alone is evidence for part of the family, not
            // a completed phase-and-delay result. Other recipes can supply
            // the remaining registered facts for the same ledger/run.
            let missing_fact = candidates.iter().any(|spec| {
                !self
                    .receipts
                    .iter()
                    .any(|receipt| has_metric(receipt, spec))
            });
            if pending || unavailable || unretained || missing_fact {
                AutoRecipeState::Partial
            } else {
                AutoRecipeState::Accepted
            }
        } else if unretained {
            AutoRecipeState::NotRetained
        } else if unavailable {
            AutoRecipeState::Unavailable
        } else if pending && !self.closed {
            AutoRecipeState::Planned
        } else {
            AutoRecipeState::NotPrepared
        }
    }
}

// Use the same distinction as the accepted document's presentation: a
// VARYING or HISTORY state without its witness is not a plotted observation.
fn has_display_evidence(
    state: MeasureState,
    value: Option<f64>,
    evidence: Option<PlotEvidence>,
) -> bool {
    matches!(
        render_evidence(state, value, evidence).mark(),
        Mark::Line(_) | Mark::Band { .. } | Mark::History { .. }
    )
}

fn same_environment(a: &MeasureRunContext, b: &MeasureRunContext) -> bool {
    a.project_hash == b.project_hash
        && a.pre_instance_id == b.pre_instance_id
        && a.post_instance_id == b.post_instance_id
        && a.wrapper == b.wrapper
        && a.sample_rate_hz == b.sample_rate_hz
        && a.buffer_frames == b.buffer_frames
}
