//! Non-RT geometry from an already selected, state-aware frequency row.
use super::MeasureDisplaySeries;
use kirin_measure::measure_presentation::{evidence_segments, ordinary_segments, EvidenceSegment};

/// Renderer-ready evidence from the complete, unfiltered planned grid.
pub struct MeasurePlotGeometry {
    pub ordinary: Vec<[(f64, f64); 2]>,
    /// Exact measured positions, including isolated points without a line.
    pub points: Vec<(f64, f64)>,
    pub evidence: Vec<EvidenceSegment>,
}

impl MeasurePlotGeometry {
    pub(super) fn from_series(series: &MeasureDisplaySeries) -> Self {
        let grid: Vec<_> = series
            .points
            .iter()
            .map(|p| (p.frequency_hz, p.visual))
            .collect();
        Self {
            ordinary: ordinary_segments(&grid).collect(),
            points: grid
                .iter()
                .filter_map(|&(hz, value)| Some((hz, value.ordinary_line_value()?)))
                .collect(),
            evidence: evidence_segments(&grid).collect(),
        }
    }
}
