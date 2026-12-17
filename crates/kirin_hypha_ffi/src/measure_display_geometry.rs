//! Non-RT geometry from an already selected, state-aware frequency row.
use super::MeasureDisplaySeries;
use kirin_measure::measure_presentation::{
    evidence_segments, ordinary_segments, EvidenceSegment, Mark, VisualPoint,
};

/// Geometry for the logarithmic frequency view. Bounds clip the display only;
/// in-range missing positions remain in the grid and never join across a gap.
pub struct MeasurePlotGeometry {
    pub ordinary: Vec<[(f64, f64); 2]>,
    /// Exact measured positions, including isolated points without a line.
    pub points: Vec<(f64, f64)>,
    pub evidence: Vec<EvidenceSegment>,
    pub evidence_points: Vec<MeasureEvidencePoint>,
}

/// An observed range or history at one position, never a normal line value.
pub enum MeasureEvidencePoint {
    Range {
        hz: f64,
        min: f64,
        max: f64,
    },
    History {
        hz: f64,
        after_silence: f64,
        after_loud: f64,
    },
}

impl MeasurePlotGeometry {
    pub(super) fn from_series(series: &MeasureDisplaySeries) -> Self {
        Self::from_grid(
            series.sample_rate_hz,
            series.points.iter().map(|p| (p.frequency_hz, p.visual)),
        )
    }

    pub(super) fn from_grid(
        sample_rate_hz: u32,
        points: impl IntoIterator<Item = (f64, VisualPoint)>,
    ) -> Self {
        let bound_hz = 10.0..=f64::from(sample_rate_hz) * 0.5;
        let grid: Vec<_> = points
            .into_iter()
            .filter(|(hz, _)| bound_hz.contains(hz))
            .collect();
        Self {
            ordinary: ordinary_segments(&grid).collect(),
            points: grid
                .iter()
                .filter_map(|&(hz, value)| Some((hz, value.ordinary_line_value()?)))
                .collect(),
            evidence: evidence_segments(&grid).collect(),
            evidence_points: grid
                .iter()
                .filter_map(|&(hz, value)| match value.mark() {
                    Mark::Band { min, max } => Some(MeasureEvidencePoint::Range { hz, min, max }),
                    Mark::History {
                        after_silence,
                        after_loud,
                    } => Some(MeasureEvidencePoint::History {
                        hz,
                        after_silence,
                        after_loud,
                    }),
                    _ => None,
                })
                .collect(),
        }
    }
}

/// Frequency stays in Hz. Named phase and group delay require their own
/// ordinate and are not interchangeable with amplitude.
#[derive(Clone, Copy, Debug)]
pub enum MeasurePlotAxis {
    AbsoluteLevel,
    ResponseDifference,
    HarmonicRelativeLevel,
    PhaseRadians,
    GroupDelaySeconds,
    GroupDelayMilliseconds,
}

impl MeasurePlotAxis {
    const fn unit(self) -> &'static str {
        match self {
            Self::AbsoluteLevel => "dBFS",
            Self::ResponseDifference => "dB",
            Self::HarmonicRelativeLevel => "dBc",
            Self::PhaseRadians => "rad",
            Self::GroupDelaySeconds => "s",
            Self::GroupDelayMilliseconds => "ms",
        }
    }

    pub(super) fn matches(self, id: &str, unit: &str) -> bool {
        unit == self.unit()
            && match self {
                Self::PhaseRadians => id == "phase",
                Self::GroupDelaySeconds | Self::GroupDelayMilliseconds => id == "group_delay",
                _ => true,
            }
    }
}
