//! §3-2 and §4-2: only evidence under the same conditions annotates a
//! previous result. An annotation is not a mutation of its underlying data.
use crate::measure_export::{ExportError, MeasureDocument, Metric, PlotPoint, PreparedMetricCurve};
use crate::measure_presentation::MeasureState;

const CHANGE_DB: f64 = 0.05;

#[derive(Clone, Debug, PartialEq)]
pub struct ChangedMetric {
    pub id: String,
    /// None is the headline value; Some is a frequency point, in Hz.
    pub frequency_hz: Option<f64>,
    pub previous_db: f64,
    pub current_db: f64,
}

pub struct ResultComparison<'a> {
    pub previous: &'a MeasureDocument,
    pub current: &'a MeasureDocument,
    pub changes: &'a [ChangedMetric],
}

/// Exact selected series side by side. The label belongs only to a
/// previous summary or previous frequency position with comparison evidence.
pub struct ComparedMetric<'a> {
    pub previous: PreparedMetricCurve<'a>,
    pub current: PreparedMetricCurve<'a>,
    changes: &'a [ChangedMetric],
}

impl ComparedMetric<'_> {
    fn selected_changes(&self) -> impl Iterator<Item = &ChangedMetric> {
        self.changes
            .iter()
            .filter(|change| change.id == self.previous.id)
    }

    pub fn previous_summary_tag(&self) -> Option<&'static str> {
        self.selected_changes()
            .any(|change| change.frequency_hz.is_none())
            .then_some("CHANGED")
    }

    pub fn previous_curve_tags(&self) -> impl Iterator<Item = (f64, &'static str)> + '_ {
        self.selected_changes()
            .filter_map(|change| Some((change.frequency_hz?, "CHANGED")))
    }
}

impl ResultComparison<'_> {
    /// Whole-document comparison indicator, not a tag for every row.
    pub fn previous_tag(&self) -> &'static str {
        "CHANGED"
    }

    pub fn metric(&self, id: &str) -> Result<Option<ComparedMetric<'_>>, ExportError> {
        let (Some(previous), Some(current)) = (
            unique(&self.previous.results, id),
            unique(&self.current.results, id),
        ) else {
            return Ok(None);
        };
        if !same_conditions(self.previous, self.current) || !same_series_shape(previous, current) {
            return Ok(None);
        }
        Ok(Some(ComparedMetric {
            previous: previous.prepare_curve(self.previous.sample_rate_hz)?,
            current: current.prepare_curve(self.current.sample_rate_hz)?,
            changes: self.changes,
        }))
    }
}

fn same_conditions(p: &MeasureDocument, c: &MeasureDocument) -> bool {
    p.schema_version == c.schema_version
        && p.hypha_version == c.hypha_version
        && p.os == c.os
        && p.wrapper == c.wrapper
        && p.daw == c.daw
        && p.project_hash == c.project_hash
        && p.pre_instance_id == c.pre_instance_id
        && p.post_instance_id == c.post_instance_id
        && p.sample_rate_hz == c.sample_rate_hz
        && p.buffer_frames == c.buffer_frames
        && p.source == c.source
        && p.plan == c.plan
        && p.condition_name == c.condition_name
        && p.measured_at_unix_ms < c.measured_at_unix_ms
}

fn unique<'a>(metrics: &'a [Metric], id: &str) -> Option<&'a Metric> {
    let mut matches = metrics.iter().filter(|m| m.id == id);
    let found = matches.next()?;
    matches.next().is_none().then_some(found)
}

fn changed(
    id: &str,
    frequency_hz: Option<f64>,
    previous: (MeasureState, Option<f64>),
    current: (MeasureState, Option<f64>),
) -> Option<ChangedMetric> {
    let (MeasureState::Measured, Some(previous_db)) = previous else {
        return None;
    };
    let (MeasureState::Measured, Some(current_db)) = current else {
        return None;
    };
    let delta = (current_db - previous_db).abs();
    // Binary subtraction of already-rounded decimal dB values can put the
    // exact 0.05 dB boundary one or two representable steps below the rule.
    // Bound the allowance to arithmetic error, never to display precision.
    let subtraction_error =
        (2.0 * f64::EPSILON * current_db.abs().max(previous_db.abs()).max(CHANGE_DB)).min(1e-10);
    if !delta.is_finite() || delta + subtraction_error < CHANGE_DB {
        return None;
    }
    Some(ChangedMetric {
        id: id.to_owned(),
        frequency_hz,
        previous_db,
        current_db,
    })
}

fn same_grid(p: &[PlotPoint], c: &[PlotPoint]) -> bool {
    p.len() == c.len()
        && p.iter()
            .zip(c)
            .all(|(p, c)| p.frequency_hz == c.frequency_hz)
}

fn same_series_shape(previous: &Metric, current: &Metric) -> bool {
    previous.unit == current.unit
        && previous.basis == current.basis
        && same_grid(&previous.curve, &current.curve)
}

pub(super) fn compare(previous: &MeasureDocument, current: &MeasureDocument) -> Vec<ChangedMetric> {
    let mut changes = Vec::new();
    if !same_conditions(previous, current) {
        return changes;
    }
    for p in &previous.results {
        let Some(c) = unique(&current.results, &p.id) else {
            continue;
        };
        if unique(&previous.results, &p.id).is_none() || p.unit != "dB" || !same_series_shape(p, c)
        {
            continue;
        }
        changes.extend(changed(&p.id, None, (p.state, p.value), (c.state, c.value)));
        for (a, b) in p.curve.iter().zip(&c.curve) {
            changes.extend(changed(
                &p.id,
                Some(a.frequency_hz),
                (a.state, a.value),
                (b.state, b.value),
            ));
        }
    }
    changes
}

#[cfg(test)]
mod tests {
    use super::super::{tests::fixture, MeasureResultOwner};
    use super::*;

    #[test]
    fn remeter_preserves_old_values_and_annotates_only_exact_measured_db_changes() {
        let (context, old) = fixture();
        let mut new = old.clone();
        new.measured_at_unix_ms += 1;
        new.results[0].value = Some(0.05);
        new.results[0].curve[0].value = Some(-0.99);
        new.results[0].curve[1].value = Some(9.0);
        new.results[0].curve[1].state = MeasureState::Varying;
        let mut owner = MeasureResultOwner::new().unwrap();
        let old_ticket = owner.begin(context.clone()).unwrap();
        owner.accept(old_ticket, old.clone()).unwrap();
        let new_ticket = owner.begin(context).unwrap();
        owner.accept(new_ticket, new.clone()).unwrap();
        let comparison = owner.comparison(new_ticket).unwrap();
        assert_eq!(comparison.previous_tag(), "CHANGED");
        assert_eq!(comparison.previous, &old);
        assert_eq!(comparison.current, &new);
        assert_eq!(
            comparison.changes,
            [ChangedMetric {
                id: "response".into(),
                frequency_hz: None,
                previous_db: 0.0,
                current_db: 0.05,
            }]
        );
        assert!(owner.comparison(old_ticket).is_none());
    }

    #[test]
    fn selected_comparison_marks_only_previous_changed_frequency_after_rows_reorder() {
        let (context, mut old) = fixture();
        let mut unaffected = old.results[0].clone();
        unaffected.id = "unaffected".into();
        old.results.push(unaffected);
        let mut new = old.clone();
        new.measured_at_unix_ms += 1;
        new.results[0].curve[0].value = Some(0.0);
        new.results.reverse();

        let mut owner = MeasureResultOwner::new().unwrap();
        let original = owner.begin(context.clone()).unwrap();
        owner.accept(original, old).unwrap();
        let result = owner.begin(context).unwrap();
        owner.accept(result, new).unwrap();
        let compare = owner.comparison(result).unwrap();

        let response = compare.metric("response").unwrap().unwrap();
        assert_eq!(response.previous_summary_tag(), None);
        assert_eq!(
            response.previous_curve_tags().collect::<Vec<_>>(),
            [(100.0, "CHANGED")]
        );
        assert_eq!(
            response.previous.points()[0].1.ordinary_line_value(),
            Some(-1.0)
        );
        assert_eq!(
            response.current.points()[0].1.ordinary_line_value(),
            Some(0.0)
        );
        let unaffected = compare.metric("unaffected").unwrap().unwrap();
        assert_eq!(unaffected.previous_summary_tag(), None);
        assert_eq!(unaffected.previous_curve_tags().count(), 0);
        assert!(compare.metric("unknown").unwrap().is_none());
    }

    #[test]
    fn remeter_does_not_compare_different_settings_or_ambiguous_series() {
        let (_, before) = fixture();
        let mut after = before.clone();
        after.measured_at_unix_ms += 1;
        after.results[0].value = Some(1.0);
        assert_eq!(compare(&before, &after).len(), 1);
        after.condition_name = "different named setup".into();
        assert!(compare(&before, &after).is_empty());
        after.condition_name.clear();
        after.results[0].curve[1].frequency_hz += 1.0;
        assert!(compare(&before, &after).is_empty());
        after.results[0].curve[1].frequency_hz -= 1.0;
        after.results.push(after.results[0].clone());
        assert!(compare(&before, &after).is_empty());
    }
}
