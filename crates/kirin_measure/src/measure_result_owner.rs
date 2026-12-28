//! Non-RT owner for one in-flight Measure result and its unified view/export.
//! Does not start capture, send data, or own the audio callback.
use crate::measure_export::{
    valid_capture_plan, valid_pair_identity, validate, write_local_json, ExportError,
    MeasureDocument, Plan, PreparedMetricCurve, Source, Wrapper,
};
use std::io::Write;
use std::sync::atomic::{AtomicU64, Ordering};

static NEXT_OWNER: AtomicU64 = AtomicU64::new(0);

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct MeasureTicket {
    owner: u64,
    generation: u64,
}

#[derive(Clone, Debug, PartialEq)]
pub struct MeasureRunContext {
    pub project_hash: String,
    pub pre_instance_id: String,
    pub post_instance_id: String,
    pub wrapper: Wrapper,
    pub sample_rate_hz: u32,
    pub buffer_frames: u32,
    pub source: Source,
    pub plan: Plan,
}

impl MeasureRunContext {
    pub(crate) fn same_capture(&self, result: &MeasureDocument) -> bool {
        self.project_hash == result.project_hash
            && self.pre_instance_id == result.pre_instance_id
            && self.post_instance_id == result.post_instance_id
            && self.wrapper == result.wrapper
            && self.sample_rate_hz == result.sample_rate_hz
            && self.buffer_frames == result.buffer_frames
            && self.source == result.source
            && self.plan == result.plan
    }
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum RejectResult {
    StaleOrForeignTicket,
    ContextMismatch,
    InvalidDocument,
}

pub struct MeasureResultOwner {
    owner: u64,
    generation: u64,
    pending: Option<(MeasureTicket, MeasureRunContext)>,
    accepted: Option<(MeasureTicket, MeasureDocument, bool)>,
    prior_complete: Option<(MeasureTicket, MeasureDocument)>,
    comparison: Option<(MeasureTicket, MeasureDocument, Vec<ChangedMetric>)>,
}

impl MeasureResultOwner {
    /// Create once for the non-RT lifetime owner, never on the audio thread.
    pub fn new() -> Option<Self> {
        let mut current = NEXT_OWNER.load(Ordering::Relaxed);
        let owner = loop {
            let next = current.checked_add(1)?;
            match NEXT_OWNER.compare_exchange_weak(
                current,
                next,
                Ordering::Relaxed,
                Ordering::Relaxed,
            ) {
                Ok(_) => break next,
                Err(observed) => current = observed,
            }
        };
        Some(Self {
            owner,
            generation: 0,
            pending: None,
            accepted: None,
            prior_complete: None,
            comparison: None,
        })
    }

    /// A new request invalidates any earlier outstanding completion. It does
    /// not relabel the last accepted document as the result of this request.
    pub fn begin(&mut self, context: MeasureRunContext) -> Option<MeasureTicket> {
        if !valid_pair_identity(
            &context.project_hash,
            &context.pre_instance_id,
            &context.post_instance_id,
        ) || !valid_capture_plan(
            context.source,
            &context.plan,
            context.sample_rate_hz,
            context.buffer_frames,
        ) {
            return None;
        }
        let generation = self.generation.checked_add(1)?;
        let ticket = MeasureTicket {
            owner: self.owner,
            generation,
        };
        self.generation = generation;
        self.pending = Some((ticket, context));
        Some(ticket)
    }

    pub fn cancel(&mut self, ticket: MeasureTicket) -> bool {
        if !self
            .pending
            .as_ref()
            .is_some_and(|(current, _)| *current == ticket)
        {
            return false;
        }
        self.pending = None;
        true
    }

    /// A malformed or foreign result cannot replace the accepted document.
    /// Exactly one valid completion consumes the current pending ticket.
    pub fn accept(
        &mut self,
        ticket: MeasureTicket,
        result: MeasureDocument,
    ) -> Result<(), RejectResult> {
        self.accept_document(ticket, result, false)
    }

    pub(super) fn accept_partial(
        &mut self,
        ticket: MeasureTicket,
        result: MeasureDocument,
    ) -> Result<(), RejectResult> {
        use crate::measure_presentation::MeasureState::NotMeasured;
        let mut states = result.results.iter().flat_map(|metric| {
            std::iter::once(metric.state).chain(metric.curve.iter().map(|point| point.state))
        });
        if !states.clone().any(|state| state == NotMeasured)
            || !states.any(|state| state != NotMeasured)
        {
            return Err(RejectResult::InvalidDocument);
        }
        self.accept_document(ticket, result, true)
    }

    fn accept_document(
        &mut self,
        ticket: MeasureTicket,
        result: MeasureDocument,
        partial: bool,
    ) -> Result<(), RejectResult> {
        let Some((current, context)) = &self.pending else {
            return Err(RejectResult::StaleOrForeignTicket);
        };
        if *current != ticket {
            return Err(RejectResult::StaleOrForeignTicket);
        }
        if !context.same_capture(&result) {
            return Err(RejectResult::ContextMismatch);
        }
        // A successful worker event needs an identified result row. Preserve
        // explicit missing rows, rather than implying an empty success.
        if result.results.is_empty() {
            return Err(RejectResult::InvalidDocument);
        }
        validate(&result).map_err(|_| RejectResult::InvalidDocument)?;
        self.pending = None;
        let previous_complete = self
            .accepted
            .take()
            .and_then(|(previous_ticket, previous, previous_partial)| {
                (!previous_partial).then_some((previous_ticket, previous))
            })
            .or_else(|| self.prior_complete.take());
        self.comparison = if partial {
            self.prior_complete = previous_complete;
            None
        } else {
            previous_complete.and_then(|(_, previous)| {
                let changes = comparison::compare(&previous, &result);
                (!changes.is_empty()).then_some((ticket, previous, changes))
            })
        };
        self.accepted = Some((ticket, result, partial));
        Ok(())
    }

    /// An interrupted observation is still the current displayed document,
    /// but never erases the last complete repeat reference.
    fn complete_reference(&self) -> Option<(MeasureTicket, &MeasureDocument)> {
        match self.accepted.as_ref()? {
            (ticket, document, false) => Some((*ticket, document)),
            (_, _, true) => self
                .prior_complete
                .as_ref()
                .map(|(ticket, document)| (*ticket, document)),
        }
    }

    /// The earlier document is read-only; CHANGED is comparison presentation,
    /// never an overwrite of the original measured values or their export.
    pub fn comparison(&self, ticket: MeasureTicket) -> Option<ResultComparison<'_>> {
        let (current, previous, changes) = self.comparison.as_ref()?;
        if *current != ticket {
            return None;
        }
        let current = self.result(ticket)?;
        Some(ResultComparison {
            previous,
            current: current.document,
            changes,
        })
    }

    /// Display and export can only use the accepted result of this ticket.
    pub fn result(&self, ticket: MeasureTicket) -> Option<AcceptedMeasure<'_>> {
        self.accepted
            .as_ref()
            .filter(|(accepted, _, _)| *accepted == ticket)
            .map(|(_, document, _)| AcceptedMeasure { document })
    }
}

pub struct AcceptedMeasure<'a> {
    document: &'a MeasureDocument,
}

impl AcceptedMeasure<'_> {
    pub fn document(&self) -> &MeasureDocument {
        self.document
    }

    pub fn curve(&self, index: usize) -> Result<Option<PreparedMetricCurve<'_>>, ExportError> {
        self.document
            .results
            .get(index)
            .map(|metric| metric.prepare_curve(self.document.sample_rate_hz))
            .transpose()
    }

    /// Select one display/export series by its canonical ID, not the current
    /// row order. Unknown IDs do not fall back to a different measurement.
    pub fn curve_by_id(
        &self,
        metric_id: &str,
    ) -> Result<Option<PreparedMetricCurve<'_>>, ExportError> {
        self.document
            .results
            .iter()
            .find(|metric| metric.id == metric_id)
            .map(|metric| metric.prepare_curve(self.document.sample_rate_hz))
            .transpose()
    }

    pub fn write_local_json(&self, sink: impl Write) -> Result<(), ExportError> {
        write_local_json(sink, self.document)
    }
}

#[path = "measure_result_comparison.rs"]
mod comparison;
pub use comparison::{ChangedMetric, ComparedMetric, ResultComparison};

#[path = "measure_signal_selection.rs"]
mod signal_selection;
pub use signal_selection::SignalPointSelection;

#[path = "measure_result_adapter.rs"]
pub mod adapter;

#[cfg(test)]
#[path = "measure_result_owner_tests.rs"]
mod tests;
