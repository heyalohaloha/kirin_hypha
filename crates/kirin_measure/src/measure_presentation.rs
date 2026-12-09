//! U29: state-to-presentation contract. No measurement or host calls.
use serde::{Deserialize, Serialize};

#[path = "measure_coherence_presentation.rs"]
pub mod coherence;
#[path = "measure_repeat_presentation.rs"]
pub mod repeats;

#[derive(Clone, Copy, Debug, Eq, PartialEq, Serialize, Deserialize)]
#[serde(rename_all = "snake_case")]
pub enum MeasureState {
    Measured,
    Varying,
    History,
    LowCoherence,
    BelowFloor,
    OutOfRange,
    Uncalibrated,
    DelayUnstable,
    NotMeasured,
    Changed,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub enum Mark {
    Empty,
    Line(f64),
    Band { min: f64, max: f64 },
    History { after_silence: f64, after_loud: f64 },
    Gap,
    Missing,
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct VisualPoint {
    state: MeasureState,
    mark: Mark,
    tag: Option<&'static str>,
}

impl VisualPoint {
    /// The underlying result status, independent of what can be drawn.
    pub fn state(self) -> MeasureState {
        self.state
    }

    pub fn mark(self) -> Mark {
        self.mark
    }

    pub fn tag(self) -> Option<&'static str> {
        self.tag
    }

    /// Only the measured state is admitted to the ordinary connected line.
    pub fn ordinary_line_value(self) -> Option<f64> {
        if let Mark::Line(value) = self.mark {
            Some(value)
        } else {
            None
        }
    }
}

pub fn visual_point(state: MeasureState, a: Option<f64>, b: Option<f64>) -> VisualPoint {
    use MeasureState::*;
    let a = a.filter(|n| n.is_finite());
    let b = b.filter(|n| n.is_finite());
    let (mark, tag) = match state {
        Measured => (a.map_or(Mark::Gap, Mark::Line), None),
        Varying => (
            match (a, b) {
                (Some(min), Some(max)) if min <= max => Mark::Band { min, max },
                _ => Mark::Gap,
            },
            Some("VARYING"),
        ),
        History => (
            match (a, b) {
                (Some(after_silence), Some(after_loud)) => Mark::History {
                    after_silence,
                    after_loud,
                },
                _ => Mark::Gap,
            },
            Some("HISTORY"),
        ),
        LowCoherence => (Mark::Gap, Some("NONLINEAR")),
        BelowFloor => (Mark::Missing, Some("BELOW FLOOR")),
        OutOfRange => (Mark::Missing, Some("OUT OF RANGE")),
        Uncalibrated => (Mark::Missing, Some("UNCALIBRATED")),
        DelayUnstable => (Mark::Missing, Some("DELAY UNSTABLE")),
        NotMeasured => (Mark::Empty, None),
        Changed => (Mark::Gap, Some("CHANGED")),
    };
    VisualPoint { state, mark, tag }
}

/// §3-3/§4-2: completed observations are not all drawable values. Keep
/// unattempted positions separate when a capture stops partway through.
#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub struct CurveCoverage {
    pub planned: usize,
    pub evaluated: usize,
    pub drawable: usize,
}

impl CurveCoverage {
    /// The result grid includes explicit placeholders for unmeasured points.
    /// Never use a filtered line or the summary row as the denominator.
    pub fn from_planned_grid(points: &[(f64, VisualPoint)]) -> Self {
        let mut coverage = Self {
            planned: points.len(),
            ..Self::default()
        };
        for &(_, point) in points {
            match point.state() {
                // CHANGED annotates earlier evidence, not a new observation.
                MeasureState::NotMeasured | MeasureState::Changed => {}
                _ => coverage.evaluated += 1,
            }
            coverage.drawable += usize::from(point.ordinary_line_value().is_some());
        }
        coverage
    }
}

/// At most one ordinary segment from each adjacent measured pair. Consumers
/// must not filter missing points first: doing so would silently bridge a gap.
/// Does not allocate, or connect a band/history comparison into this line.
pub fn ordinary_segments(
    points: &[(f64, VisualPoint)],
) -> impl Iterator<Item = [(f64, f64); 2]> + '_ {
    points.windows(2).filter_map(|pair| {
        let (x1, a) = pair[0];
        let (x2, b) = pair[1];
        if !x1.is_finite() || !x2.is_finite() || x1 < 0.0 || x1 >= x2 {
            return None;
        }
        Some([
            (x1, a.ordinary_line_value()?),
            (x2, b.ordinary_line_value()?),
        ])
    })
}

#[cfg(test)]
mod tests {
    use super::*;
    #[test]
    fn only_measured_draws_the_line_and_state_specific_layers_are_distinct() {
        use MeasureState::*;
        for (state, mark, tag) in [
            (Measured, Mark::Line(-3.1), None),
            (
                Varying,
                Mark::Band {
                    min: -3.1,
                    max: -2.4,
                },
                Some("VARYING"),
            ),
            (
                History,
                Mark::History {
                    after_silence: -3.1,
                    after_loud: -2.4,
                },
                Some("HISTORY"),
            ),
            (LowCoherence, Mark::Gap, Some("NONLINEAR")),
            (BelowFloor, Mark::Missing, Some("BELOW FLOOR")),
            (OutOfRange, Mark::Missing, Some("OUT OF RANGE")),
            (Uncalibrated, Mark::Missing, Some("UNCALIBRATED")),
            (DelayUnstable, Mark::Missing, Some("DELAY UNSTABLE")),
            (NotMeasured, Mark::Empty, None),
            (Changed, Mark::Gap, Some("CHANGED")),
        ] {
            let point = visual_point(state, Some(-3.1), Some(-2.4));
            assert_eq!(point.state(), state);
            assert_eq!(point.mark(), mark);
            assert_eq!(point.tag(), tag);
            assert_eq!(
                point.ordinary_line_value(),
                (state == Measured).then_some(-3.1)
            );
        }
        assert_eq!(visual_point(Measured, Some(f64::NAN), None).mark, Mark::Gap);
        assert_eq!(visual_point(Varying, Some(1.0), Some(0.0)).mark, Mark::Gap);
    }

    #[test]
    fn segments_never_bridge_nonmeasured_or_invalid_grid_edges() {
        use MeasureState::*;
        let point = |state, value| visual_point(state, Some(value), Some(value + 1.0));
        let points = [
            (10.0, point(Measured, -2.0)),
            (20.0, point(Measured, -1.0)),
            (30.0, point(LowCoherence, 0.0)),
            (40.0, point(Measured, 1.0)),
            (50.0, point(Varying, 2.0)),
            (60.0, point(History, 3.0)),
            (70.0, point(Measured, 4.0)),
            (70.0, point(Measured, 5.0)),
            (80.0, point(Measured, 6.0)),
            (f64::NAN, point(Measured, 7.0)),
        ];
        assert_eq!(
            ordinary_segments(&points).collect::<Vec<_>>(),
            [[(10.0, -2.0), (20.0, -1.0)], [(70.0, 5.0), (80.0, 6.0)],]
        );
    }
}
