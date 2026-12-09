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
    fn same_capture(&self, result: &MeasureDocument) -> bool {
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
    accepted: Option<(MeasureTicket, MeasureDocument)>,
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
        let Some((current, context)) = &self.pending else {
            return Err(RejectResult::StaleOrForeignTicket);
        };
        if *current != ticket {
            return Err(RejectResult::StaleOrForeignTicket);
        }
        if !context.same_capture(&result) {
            return Err(RejectResult::ContextMismatch);
        }
        validate(&result).map_err(|_| RejectResult::InvalidDocument)?;
        self.pending = None;
        self.comparison = self.accepted.take().and_then(|(_, previous)| {
            let changes = comparison::compare(&previous, &result);
            (!changes.is_empty()).then_some((ticket, previous, changes))
        });
        self.accepted = Some((ticket, result));
        Ok(())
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
            .filter(|(accepted, _)| *accepted == ticket)
            .map(|(_, document)| AcceptedMeasure { document })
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
pub use comparison::{ChangedMetric, ResultComparison};

#[path = "measure_result_adapter.rs"]
pub mod adapter;

#[cfg(test)]
mod tests {
    use super::*;
    use crate::measure_export::{read_local_json, Basis, Metric, PlotPoint, SCHEMA_VERSION};
    use crate::measure_presentation::MeasureState;

    pub(super) fn fixture() -> (MeasureRunContext, MeasureDocument) {
        let plan = Plan {
            id: "capture".into(),
            signal: None,
            seed: None,
            levels_dbfs: vec![],
            frequencies_hz: vec![],
            step_frames: vec![],
            sync_prefix: None,
            duration_samples: 240,
            repeats: 3,
            delay_samples: None,
            calibration_id: None,
        };
        let source = Source::Sound {
            start_sample: 16,
            end_sample_exclusive: 256,
        };
        let context = MeasureRunContext {
            project_hash: "fixture-project".into(),
            pre_instance_id: "12345678-1234-4000-8000-000000000001".into(),
            post_instance_id: "12345678-1234-4000-8000-000000000002".into(),
            wrapper: Wrapper::Au,
            sample_rate_hz: 48_000,
            buffer_frames: 128,
            source,
            plan: plan.clone(),
        };
        let point = |frequency_hz, value| PlotPoint {
            frequency_hz,
            value: Some(value),
            spread: Some(0.0),
            state: MeasureState::Measured,
            evidence: None,
        };
        let doc = MeasureDocument {
            schema_version: SCHEMA_VERSION,
            hypha_version: "1.1.60".into(),
            os: "macOS".into(),
            wrapper: context.wrapper,
            measured_at_unix_ms: 1,
            daw: "Logic".into(),
            sample_rate_hz: context.sample_rate_hz,
            buffer_frames: context.buffer_frames,
            project_hash: context.project_hash.clone(),
            pre_instance_id: context.pre_instance_id.clone(),
            post_instance_id: context.post_instance_id.clone(),
            pair_name: "pair".into(),
            source,
            condition_name: String::new(),
            plan,
            results: vec![Metric {
                id: "response".into(),
                unit: "dB".into(),
                value: Some(0.0),
                basis: Basis::Raw,
                spread: Some(0.0),
                state: MeasureState::Measured,
                evidence: None,
                curve: vec![point(100.0, -1.0), point(200.0, 2.0)],
            }],
            judgment: None,
        };
        (context, doc)
    }

    #[test]
    fn only_current_valid_result_reaches_same_view_and_export() {
        let (context, doc) = fixture();
        let mut owner = MeasureResultOwner::new().unwrap();
        let mut other = MeasureResultOwner::new().unwrap();
        let _ = other.begin(context.clone()).unwrap();
        let foreign = other.begin(context.clone()).unwrap();
        let old = owner.begin(context.clone()).unwrap();
        let current = owner.begin(context.clone()).unwrap();
        assert!(!owner.cancel(old));
        for stale in [old, foreign] {
            assert_eq!(
                owner.accept(stale, doc.clone()),
                Err(RejectResult::StaleOrForeignTicket)
            );
        }
        let mut wrong_route = doc.clone();
        wrong_route.buffer_frames = 64;
        assert_eq!(
            owner.accept(current, wrong_route),
            Err(RejectResult::ContextMismatch)
        );
        let mut invalid = doc.clone();
        invalid.results[0].value = Some(f64::INFINITY);
        assert_eq!(
            owner.accept(current, invalid),
            Err(RejectResult::InvalidDocument)
        );
        assert!(owner.result(current).is_none());
        owner.accept(current, doc.clone()).unwrap();
        {
            let accepted = owner.result(current).unwrap();
            let curve = accepted.curve(0).unwrap().unwrap();
            assert_eq!(
                curve.ordinary_segments().collect::<Vec<_>>(),
                [[(100.0, -1.0), (200.0, 2.0)]]
            );
            let mut json = Vec::new();
            accepted.write_local_json(&mut json).unwrap();
            assert_eq!(read_local_json(json.as_slice()).unwrap(), doc);
        }
        assert_eq!(
            owner.accept(current, doc.clone()),
            Err(RejectResult::StaleOrForeignTicket)
        );
        let cancelled = owner.begin(context).unwrap();
        assert!(owner.cancel(cancelled));
        assert_eq!(
            owner.accept(cancelled, doc),
            Err(RejectResult::StaleOrForeignTicket)
        );
        assert!(owner.result(cancelled).is_none());
        assert!(owner.result(current).is_some());
    }

    #[test]
    fn named_curve_and_local_document_agree_even_if_rows_are_reordered() {
        let (context, mut doc) = fixture();
        let mut different = doc.results[0].clone();
        different.id = "second-series".into();
        different.value = Some(42.0);
        doc.results.insert(0, different);

        let mut ambiguous = doc.clone();
        ambiguous.results[0].id = doc.results[1].id.clone();
        let mut owner = MeasureResultOwner::new().unwrap();
        let ticket = owner.begin(context).unwrap();
        assert_eq!(
            owner.accept(ticket, ambiguous.clone()),
            Err(RejectResult::InvalidDocument)
        );
        assert!(owner.result(ticket).is_none());
        assert!(matches!(
            write_local_json(Vec::new(), &ambiguous),
            Err(ExportError::Invalid)
        ));
        let invalid_json = serde_json::to_vec(&ambiguous).unwrap();
        assert!(matches!(
            read_local_json(invalid_json.as_slice()),
            Err(ExportError::Invalid)
        ));

        owner.accept(ticket, doc).unwrap();
        let accepted = owner.result(ticket).unwrap();
        let curve = accepted.curve_by_id("response").unwrap().unwrap();
        assert_eq!(curve.summary().ordinary_line_value(), Some(0.0));
        assert!(accepted.curve_by_id("RESPONSE").unwrap().is_none());
        let mut json = Vec::new();
        accepted.write_local_json(&mut json).unwrap();
        let reopened = read_local_json(json.as_slice()).unwrap();
        assert_eq!(reopened.results[1].id, curve.id);
        assert_eq!(
            reopened.results[1].value,
            curve.summary().ordinary_line_value()
        );
    }

    #[test]
    fn partial_curve_keeps_evaluated_gap_and_unmeasured_position_distinct_on_readback() {
        use crate::measure_presentation::{CurveCoverage, Mark};
        let (context, mut doc) = fixture();
        let points = &mut doc.results[0].curve;
        points[1].state = MeasureState::LowCoherence;
        points[1].value = None;
        points[1].spread = None;
        points.push(PlotPoint {
            frequency_hz: 300.0,
            value: None,
            spread: None,
            state: MeasureState::NotMeasured,
            evidence: None,
        });
        let expected = CurveCoverage {
            planned: 3,
            evaluated: 2,
            drawable: 1,
        };
        let mut owner = MeasureResultOwner::new().unwrap();
        let ticket = owner.begin(context).unwrap();
        owner.accept(ticket, doc).unwrap();
        let accepted = owner.result(ticket).unwrap();
        let curve = accepted.curve_by_id("response").unwrap().unwrap();
        assert_eq!(curve.coverage(), expected);
        assert_eq!(curve.points()[1].1.mark(), Mark::Gap);
        assert_eq!(curve.points()[1].1.tag(), Some("NONLINEAR"));
        assert_eq!(curve.points()[2].1.mark(), Mark::Empty);
        assert_eq!(curve.points()[2].1.tag(), None);
        assert_eq!(curve.ordinary_segments().count(), 0);

        let mut json = Vec::new();
        accepted.write_local_json(&mut json).unwrap();
        let reopened = read_local_json(json.as_slice()).unwrap();
        let from_disk = reopened.results[0]
            .prepare_curve(reopened.sample_rate_hz)
            .unwrap();
        assert_eq!(from_disk.coverage(), expected);
        assert_eq!(from_disk.points(), curve.points());
    }

    #[test]
    fn changed_annotation_cannot_arrive_as_new_measurement_or_local_file() {
        let (context, doc) = fixture();
        let mut owner = MeasureResultOwner::new().unwrap();
        let ticket = owner.begin(context).unwrap();
        for summary in [true, false] {
            let mut invalid = doc.clone();
            if summary {
                invalid.results[0].state = MeasureState::Changed;
            } else {
                invalid.results[0].curve[0].state = MeasureState::Changed;
            }
            assert!(invalid.results[0]
                .prepare_curve(invalid.sample_rate_hz)
                .is_err());
            assert_eq!(
                owner.accept(ticket, invalid.clone()),
                Err(RejectResult::InvalidDocument)
            );
            assert!(matches!(
                write_local_json(Vec::new(), &invalid),
                Err(ExportError::Invalid)
            ));
            let json = serde_json::to_vec(&invalid).unwrap();
            assert!(matches!(
                read_local_json(json.as_slice()),
                Err(ExportError::Invalid)
            ));
        }
        assert!(owner.result(ticket).is_none());
        owner.accept(ticket, doc).unwrap();
        assert!(owner.result(ticket).is_some());
    }

    #[test]
    fn pair_identity_uses_the_entire_opaque_id_and_rejects_paths_before_dispatch() {
        let (context, doc) = fixture();
        let mut owner = MeasureResultOwner::new().unwrap();
        let ticket = owner.begin(context.clone()).unwrap();
        let mut malformed = context.clone();
        malformed.post_instance_id = "opaque/../path".into();
        assert!(owner.begin(malformed).is_none());
        let mut wrong_pair = doc.clone();
        wrong_pair.post_instance_id = "12345678-1234-4000-8000-000000000003".into();
        assert_eq!(
            owner.accept(ticket, wrong_pair),
            Err(RejectResult::ContextMismatch)
        );
        owner.accept(ticket, doc.clone()).unwrap();
        assert_eq!(owner.result(ticket).unwrap().document(), &doc);
    }

    #[test]
    fn invalid_capture_plan_does_not_replace_the_valid_pending_request() {
        use crate::measure_export::SignalKind;
        let (context, doc) = fixture();
        let mut owner = MeasureResultOwner::new().unwrap();
        let ticket = owner.begin(context.clone()).unwrap();
        let mut wrong_length = context.clone();
        wrong_length.plan.duration_samples -= 1;
        assert!(owner.begin(wrong_length).is_none());
        let mut wrong_seed = context;
        wrong_seed.source = Source::Signal;
        wrong_seed.plan.signal = Some(SignalKind::Pink);
        assert!(owner.begin(wrong_seed).is_none());
        let mut invalid_result = doc.clone();
        invalid_result.plan.duration_samples = u64::MAX;
        assert_eq!(
            owner.accept(ticket, invalid_result),
            Err(RejectResult::ContextMismatch)
        );
        owner.accept(ticket, doc.clone()).unwrap();
        assert_eq!(owner.result(ticket).unwrap().document(), &doc);
    }
}
