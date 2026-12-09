//! U29: state-to-presentation contract. No measurement or host calls.
use serde::{Deserialize, Serialize};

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
    pub mark: Mark,
    pub tag: Option<&'static str>,
}

impl VisualPoint {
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
    VisualPoint { mark, tag }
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
            assert_eq!(point, VisualPoint { mark, tag });
            assert_eq!(
                point.ordinary_line_value(),
                (state == Measured).then_some(-3.1)
            );
        }
        assert_eq!(visual_point(Measured, Some(f64::NAN), None).mark, Mark::Gap);
        assert_eq!(visual_point(Varying, Some(1.0), Some(0.0)).mark, Mark::Gap);
    }
}
