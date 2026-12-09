//! §3-2 and §4-2: only evidence under the same conditions annotates a
//! previous result. An annotation is not a mutation of its underlying data.
use crate::measure_export::{MeasureDocument, Metric, PlotPoint};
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

impl ResultComparison<'_> {
    pub fn previous_tag(&self) -> &'static str {
        "CHANGED"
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
    if !delta.is_finite() || delta < CHANGE_DB {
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

pub(super) fn compare(previous: &MeasureDocument, current: &MeasureDocument) -> Vec<ChangedMetric> {
    let mut changes = Vec::new();
    if !same_conditions(previous, current) {
        return changes;
    }
    for p in &previous.results {
        let Some(c) = unique(&current.results, &p.id) else {
            continue;
        };
        if unique(&previous.results, &p.id).is_none()
            || p.unit != "dB"
            || c.unit != p.unit
            || p.basis != c.basis
            || !same_grid(&p.curve, &c.curve)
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
