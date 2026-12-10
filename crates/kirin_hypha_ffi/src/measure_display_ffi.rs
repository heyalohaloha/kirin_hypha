//! Processor-owned non-RT MEASURE lifetime and owned view projection.
//! The current live-meter ABI does not own MeasureResultAdapter and is not used here.

use kirin_measure::measure_export::{Basis, ExportError, Source};
use kirin_measure::measure_presentation::{CurveCoverage, VisualPoint};
use kirin_measure::measure_result_owner::adapter::{MeasureResultAdapter, RunState};
use crate::measure_export_ffi::MeasureFileRequests;

/// Opaque to the editor and independent of the replaceable live engine.
pub struct KirinMeasureDisplayOwner {
    adapter: MeasureResultAdapter,
    files: MeasureFileRequests,
}

impl Drop for KirinMeasureDisplayOwner {
    fn drop(&mut self) {
        self.files.retire(&mut self.adapter);
        if let RunState::Pending(ticket) | RunState::Stopping(ticket) = self.adapter.state() {
            self.adapter.cancel(ticket);
        }
        // Accepted tickets die with the adapter. No ticket or borrowed result escapes to C.
    }
}

/// Call once on the POST processor's non-RT service path.
#[no_mangle]
pub extern "C" fn kirin_hypha_measure_display_owner_create() -> *mut KirinMeasureDisplayOwner {
    MeasureResultAdapter::new().map_or(std::ptr::null_mut(), |adapter| {
        Box::into_raw(Box::new(KirinMeasureDisplayOwner {
            adapter,
            files: MeasureFileRequests::default(),
        }))
    })
}

/// # Safety
/// A non-null pointer must come from create and have no outstanding calls.
/// This consumes it exactly once, outside the audio thread.
#[no_mangle]
pub unsafe extern "C" fn kirin_hypha_measure_display_owner_destroy(
    owner: *mut KirinMeasureDisplayOwner,
) {
    if !owner.is_null() {
        drop(unsafe { Box::from_raw(owner) });
    }
}

/// Values must be copied while the non-RT result owner is held. No pointer or
/// string view into the adapter may outlive that owner or reach the UI bridge.
#[derive(Debug)]
pub struct MeasureDisplaySeries {
    pub id: String,
    pub unit: String,
    pub basis: Basis,
    pub source: Source,
    pub sample_rate_hz: u32,
    pub state: RunState,
    pub summary: VisualPoint,
    pub summary_spread: Option<f64>,
    pub points: Vec<MeasureDisplayPoint>,
    pub coverage: CurveCoverage,
}

#[derive(Debug)]
pub struct MeasureDisplayPoint {
    pub frequency_hz: f64,
    pub visual: VisualPoint,
    pub spread: Option<f64>,
}

/// Project one exact series and put a bound on the number of copied points.
/// A result or series that is absent is not a measured zero. The outer
/// controller owns selection identity and must discard obsolete completions.
pub fn copy_current_series(
    adapter: &MeasureResultAdapter,
    id: &str,
    max_points: usize,
) -> Result<Option<MeasureDisplaySeries>, ExportError> {
    let Some(current) = adapter.current_result() else {
        return Ok(None);
    };
    let doc = current.document();
    let Some(metric) = doc.results.iter().find(|metric| metric.id == id) else {
        return Ok(None);
    };
    if metric.curve.len() > max_points {
        return Err(ExportError::TooLarge);
    }
    let prepared = metric.prepare_curve(doc.sample_rate_hz)?;
    let points = prepared
        .points()
        .iter()
        .zip(&metric.curve)
        .map(|(&(frequency_hz, visual), point)| MeasureDisplayPoint {
            frequency_hz,
            visual,
            spread: point.spread,
        })
        .collect();
    Ok(Some(MeasureDisplaySeries {
        id: prepared.id.to_owned(),
        unit: prepared.unit.to_owned(),
        basis: prepared.basis,
        source: doc.source,
        sample_rate_hz: doc.sample_rate_hz,
        state: adapter.state(),
        summary: prepared.summary(),
        summary_spread: metric.spread,
        points,
        coverage: prepared.coverage(),
    }))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn unstarted_measure_has_no_series_instead_of_zero() {
        let adapter = MeasureResultAdapter::new().expect("test owner");
        assert!(copy_current_series(&adapter, "absent", 0)
            .expect("empty is valid")
            .is_none());
    }
}
