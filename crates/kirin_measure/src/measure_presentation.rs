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
    use self::MeasureState::*;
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
        NotMeasured => (Mark::Empty, Some("NOT MEASURED")),
        Changed => (Mark::Gap, Some("CHANGED")),
    };
    VisualPoint { state, mark, tag }
}

/// §3-3/§4-2: completed observations are not all drawable values. Record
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

pub type CurveSegment = [(f64, f64); 2];

/// Separate paint layers: a range is an area, while a history comparison
/// has two explicitly identified lines. Neither is an ordinary measured line.
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum EvidenceSegment {
    Band {
        lower: CurveSegment,
        upper: CurveSegment,
    },
    History {
        after_silence: CurveSegment,
        after_loud: CurveSegment,
    },
}

fn adjacent_grid(
    points: &[(f64, VisualPoint)],
) -> impl Iterator<Item = [(f64, VisualPoint); 2]> + '_ {
    points.windows(2).filter_map(|pair| {
        let (x1, _) = pair[0];
        let (x2, _) = pair[1];
        (x1.is_finite() && x2.is_finite() && x1 >= 0.0 && x1 < x2).then_some([pair[0], pair[1]])
    })
}

/// Build range and history marks without connecting over missing evidence,
/// between states, or across malformed grid positions.
pub fn evidence_segments(
    points: &[(f64, VisualPoint)],
) -> impl Iterator<Item = EvidenceSegment> + '_ {
    adjacent_grid(points).filter_map(|[(x1, a), (x2, b)]| match (a.mark(), b.mark()) {
        (
            Mark::Band {
                min: low1,
                max: high1,
            },
            Mark::Band {
                min: low2,
                max: high2,
            },
        ) => Some(EvidenceSegment::Band {
            lower: [(x1, low1), (x2, low2)],
            upper: [(x1, high1), (x2, high2)],
        }),
        (
            Mark::History {
                after_silence: quiet1,
                after_loud: loud1,
            },
            Mark::History {
                after_silence: quiet2,
                after_loud: loud2,
            },
        ) => Some(EvidenceSegment::History {
            after_silence: [(x1, quiet1), (x2, quiet2)],
            after_loud: [(x1, loud1), (x2, loud2)],
        }),
        _ => None,
    })
}

/// At most one ordinary segment from each adjacent measured pair. Consumers
/// must not filter missing points first: doing so would silently bridge a gap.
/// Does not allocate, or connect a band/history comparison into this line.
pub fn ordinary_segments(
    points: &[(f64, VisualPoint)],
) -> impl Iterator<Item = [(f64, f64); 2]> + '_ {
    adjacent_grid(points).filter_map(|[(x1, a), (x2, b)]| {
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
        use self::MeasureState::*;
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
            (NotMeasured, Mark::Empty, Some("NOT MEASURED")),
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
        use self::MeasureState::*;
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
    #[test]
    fn range_and_history_layers_are_separate_and_respect_missing_points() {
        use self::MeasureState::*;
        let point = |hz, state, a, b| (hz, visual_point(state, a, b));
        let points = [
            point(100.0, Varying, Some(-2.0), Some(1.0)),
            point(200.0, Varying, Some(-3.0), Some(4.0)),
            point(300.0, Varying, None, None),
            point(400.0, Varying, Some(-1.0), Some(2.0)),
            point(500.0, History, Some(-2.0), Some(2.0)),
            point(600.0, History, Some(3.0), Some(-3.0)),
            point(700.0, NotMeasured, None, None),
            point(800.0, History, Some(1.0), Some(5.0)),
            point(800.0, History, Some(2.0), Some(6.0)),
            point(900.0, Measured, Some(0.0), None),
            point(1000.0, Measured, Some(1.0), None),
        ];
        assert_eq!(
            evidence_segments(&points).collect::<Vec<_>>(),
            [
                EvidenceSegment::Band {
                    lower: [(100.0, -2.0), (200.0, -3.0)],
                    upper: [(100.0, 1.0), (200.0, 4.0)],
                },
                EvidenceSegment::History {
                    after_silence: [(500.0, -2.0), (600.0, 3.0)],
                    after_loud: [(500.0, 2.0), (600.0, -3.0)],
                },
            ]
        );
        assert_eq!(
            ordinary_segments(&points).collect::<Vec<_>>(),
            [[(900.0, 0.0), (1000.0, 1.0)]]
        );
    }
}
