//! Retire transient Watch data without closing the selected editor.
use super::*;

impl WatchMetadata {
    /// Non-audio format, window or host state boundary; no file, permission or reverse action.
    pub fn retire_format_observations(&self) {
        if let Ok(mut current) = self.inner.lock() {
            let row = Arc::make_mut(&mut current);
            retire_pair(row);
            row.meter_run_summary = None;
            row.meter_detail_prefs = None;
            row.reference_lu = None;
            row.reference_compare = None;
            row.reference_meters = None;
            row.reference_series = reference_series::SeriesState::default();
            row.reference_state = None;
            row.reference_match = None;
            row.chain_ab = None;
            row.reference_version_state = None;
            self.format_scope.fetch_add(1, Ordering::Release);
        }
    }

    /// Non-audio writer boundary. Retain the independently owned A/B return facts.
    pub(super) fn retire_pair_observations(&self) {
        if let Ok(mut current) = self.inner.lock() {
            retire_pair(Arc::make_mut(&mut current));
            self.format_scope.fetch_add(1, Ordering::Release);
        }
    }
}

fn retire_pair(row: &mut Metadata) {
    row.spectrum_compare = None;
    row.spectrum_marks = None;
    row.spectrum_psb = None;
    row.spectrum_low_peaks = None;
    row.time_pair_proof = None;
    row.clear_time_sharp();
    row.sharp_needle = None;
    row.meter_pre_needle = None;
    row.reference_lu_detail = None;
}
