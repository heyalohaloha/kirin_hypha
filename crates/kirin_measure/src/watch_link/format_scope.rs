//! Retire transient Watch data without closing the selected editor.
use super::*;

impl WatchMetadata {
    /// Non-audio host format boundary. No measurement, file, permission or reverse action.
    pub fn retire_format_observations(&self) {
        if let Ok(mut current) = self.inner.lock() {
            let row = Arc::make_mut(&mut current);
            row.spectrum_compare = None;
            row.spectrum_marks = None;
            row.spectrum_psb = None;
            row.spectrum_low_peaks = None;
            row.time_pair_proof = None;
            row.meter_run_summary = None;
            row.time_sharp = None;
            row.sharp_needle = None;
            row.meter_detail_prefs = None;
            row.meter_pre_needle = None;
            row.reference_lu_detail = None;
            row.reference_state = None;
            row.reference_match = None;
            row.chain_ab = None;
            row.reference_version_state = None;
            self.format_scope.fetch_add(1, Ordering::Release);
        }
    }
}
