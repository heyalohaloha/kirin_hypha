//! AUTO→SIGNAL inspection handoff; never edits a plan or starts capture.
use super::{AcceptedMeasure, Plan, Source};
use crate::measure_export::{Basis, SignalKind};
use crate::measure_presentation::MeasureState;

/// Exact known conditions of one displayed point. The receiving view may
/// offer a manual edit from this starting point, not silently run the plan.
pub struct SignalPointSelection<'a> {
    pub metric_id: &'a str,
    pub frequency_hz: f64,
    pub level_dbfs: f64,
    pub signal: SignalKind,
    pub basis: Basis,
    pub original_plan: &'a Plan,
}

impl AcceptedMeasure<'_> {
    /// A level-by-frequency grid requires an explicit point-to-level mapping
    /// before it can be carried over. Never default to the first level.
    pub fn signal_point_selection(
        &self,
        metric_id: &str,
        frequency_hz: f64,
    ) -> Option<SignalPointSelection<'_>> {
        let doc = self.document();
        if doc.source != Source::Signal || !frequency_hz.is_finite() || frequency_hz <= 0.0 {
            return None;
        }
        let [level_dbfs] = doc.plan.levels_dbfs.as_slice() else {
            return None;
        };
        if !doc.plan.frequencies_hz.contains(&frequency_hz) {
            return None;
        }
        let metric = doc.results.iter().find(|metric| metric.id == metric_id)?;
        let index = metric
            .curve
            .binary_search_by(|point| point.frequency_hz.total_cmp(&frequency_hz))
            .ok()?;
        if metric.curve[index].state == MeasureState::OutOfRange {
            return None;
        }
        Some(SignalPointSelection {
            metric_id: &metric.id,
            frequency_hz,
            level_dbfs: *level_dbfs,
            signal: doc.plan.signal?,
            basis: metric.basis,
            original_plan: &doc.plan,
        })
    }
}

#[cfg(test)]
mod tests {
    use super::super::{tests::fixture, MeasureResultOwner};
    use super::*;

    #[test]
    fn signal_selection_carries_exact_known_point_without_changing_the_document() {
        let (mut context, mut doc) = fixture();
        let mut owner = MeasureResultOwner::new().unwrap();
        let sound = owner.begin(context.clone()).unwrap();
        owner.accept(sound, doc.clone()).unwrap();
        assert!(owner
            .result(sound)
            .unwrap()
            .signal_point_selection("response", 100.0)
            .is_none());

        context.source = Source::Signal;
        context.plan.signal = Some(SignalKind::Sine);
        context.plan.frequencies_hz = vec![100.0];
        context.plan.levels_dbfs = vec![-18.0];
        doc.source = context.source;
        doc.plan = context.plan.clone();
        let exact = owner.begin(context.clone()).unwrap();
        owner.accept(exact, doc.clone()).unwrap();
        let accepted = owner.result(exact).unwrap();
        let selection = accepted.signal_point_selection("response", 100.0).unwrap();
        assert_eq!(
            (
                selection.metric_id,
                selection.frequency_hz,
                selection.level_dbfs
            ),
            ("response", 100.0, -18.0)
        );
        assert_eq!(selection.signal, SignalKind::Sine);
        assert_eq!(selection.original_plan, &doc.plan);
        assert!(accepted.signal_point_selection("response", 200.0).is_none());
        assert!(accepted.signal_point_selection("unknown", 100.0).is_none());
        assert_eq!(accepted.document(), &doc);

        context.plan.levels_dbfs.push(-30.0);
        doc.plan = context.plan.clone();
        let ambiguous = owner.begin(context).unwrap();
        owner.accept(ambiguous, doc).unwrap();
        assert!(owner
            .result(ambiguous)
            .unwrap()
            .signal_point_selection("response", 100.0)
            .is_none());
    }
}
