//! Exact Meter Session and intermediate Record summaries; final Record sealing stays canonical.
use super::*;

impl MeasureEngine {
    pub(crate) fn enable_session_summary_cache(&mut self) -> Result<(), String> {
        self.ebu
            .enable_cached_summary_queries()
            .map_err(|error| format!("enable_cached_summary_queries: {error:?}"))
    }

    /// Per-channel samples actually submitted to EBU, including a settled pause tail.
    pub(crate) fn session_processed_frames(&self) -> u64 {
        self.ebu_frames
    }

    pub(crate) fn lra_for_record_display(&self, value: Option<f64>) -> Option<f64> {
        (self.ebu_frames.saturating_sub(self.lra_display_origin) >= self.lra_display_minimum_frames)
            .then_some(value)
            .flatten()
    }

    pub(super) fn last_added_peak(&self) -> f64 {
        (0..self.n_channels as u32)
            .filter_map(|ch| self.ebu.prev_true_peak(ch).ok())
            .fold(0.0_f64, f64::max)
    }

    fn unresolved_pause_pcm(&self, pending_frames: u64) -> Option<&[f64]> {
        let unseen = self.accum.get(self.ebu_precounted..)?;
        (self.true_peak_prefix_valid
            && self.accum.len() < self.analysis_target
            && unseen.len().is_multiple_of(self.n_channels)
            && u64::try_from(unseen.len() / self.n_channels).ok() == Some(pending_frames))
        .then_some(unseen)
    }

    /// Worker only. Settle the exact real accepted suffix; retain it for the TIME cadence.
    /// Mark the prefix and advance the frame count only after EBU has accepted it.
    pub(crate) fn settle_session_pause(&mut self, pending_frames: u64) -> bool {
        if self.unresolved_pause_pcm(pending_frames).is_none() {
            return false;
        }
        if pending_frames == 0 {
            return true;
        }
        match self.ebu.add_frames_f64(&self.accum[self.ebu_precounted..]) {
            Ok(()) => {
                self.ebu_frames += pending_frames;
                self.ebu_precounted = self.accum.len();
                self.ebu_precounted_peak = self.ebu_precounted_peak.max(self.last_added_peak());
                true
            }
            Err(error) => {
                self.true_peak_prefix_valid = false;
                log::warn!("[engine] stopped session tail not confirmed ({error:?})");
                false
            }
        }
    }

    /// 100 ms の区切りにまだ出していない受け取り済みの音（古い順の 2 片）。
    pub(crate) fn unpublished_pcm(&self) -> [&[f64]; 2] {
        [&self.publish_buf, &self.accum]
    }

    /// その端の True Peak（dBTP）。10 ms ごとに測った値と、停止で確定した残りから読むだけ。
    pub(crate) fn unpublished_true_peak_dbtp(&self) -> Option<f64> {
        if !true_peak_rate_supported(self.ebu.rate()) || !self.true_peak_prefix_valid {
            return None;
        }
        let published = self
            .analysis_frames
            .saturating_sub((self.publish_buf.len() / self.n_channels) as u64);
        let peak = self
            .tp_window
            .iter()
            .filter(|&&(_, end)| end > published)
            .fold(self.ebu_precounted_peak, |peak, &(value, _)| {
                peak.max(value)
            });
        Some(peak)
            .filter(|v| v.is_finite() && *v > 0.0)
            .map(|v| 20.0 * v.log10())
            .filter(|db| *db > TP_VALID_FLOOR_DBTP)
    }

    /// The exact next EBU chunk also follows the variable cadence at nonround rates.
    pub(crate) fn next_analysis_chunk_frames(&self) -> u64 {
        (self.analysis_target / self.n_channels) as u64
    }

    /// Read-only peek through the exact number of accepted real frames still below 10 ms.
    pub(crate) fn stopped_max_tp(&self, pending_frames: u64) -> Option<f64> {
        if !true_peak_rate_supported(self.ebu.rate()) {
            return None;
        }
        self.ebu
            .true_peak_at_cutoff_with_pending_f64(self.unresolved_pause_pcm(pending_frames)?)
            .filter(|v| v.is_finite() && *v > 0.0)
            .map(|v| 20.0 * v.log10())
            .filter(|db| *db > TP_VALID_FLOOR_DBTP)
    }

    /// Detached Path 2 proof only. Ordinary Pause/Bypass has no exact EOF authority.
    /// Process the existing non-padded, already-admitted PCM without creating a TIME cell.
    #[cfg(test)]
    pub(crate) fn seal_exact_offline_tail(&mut self, expected: u64) -> bool {
        if !self.settle_session_pause(expected) {
            return false;
        }
        self.ebu_precounted = 0;
        self.ebu_precounted_peak = 0.0;
        self.analysis_frames = self.analysis_frames.saturating_add(expected);
        self.accum.clear();
        self.publish_buf.clear(); // an incomplete 100-ms cell is not a history point
        true
    }

    /// Same real prefix and buffered remainder, but no new complete I/LRA gate.
    pub(crate) fn pending_loudness_gates_unchanged(&self, pending_frames: u64) -> bool {
        self.unresolved_pause_pcm(pending_frames)
            .is_some_and(|pcm| {
                self.ebu
                    .pending_loudness_gates_unchanged(pcm.len() / self.n_channels)
            })
    }

    /// Original gating energies and logarithmic queries. Record keeps its scalar finalization.
    pub(crate) fn cached_session_summary(&self) -> SessionSummary {
        if !self.true_peak_prefix_valid {
            return SessionSummary {
                layout: Some(self.layout),
                ..SessionSummary::default()
            };
        }
        SessionSummary {
            lufs_i: self
                .ebu
                .loudness_global_cached()
                .ok()
                .filter(|_| metric_rate_supported(self.ebu.rate(), RateMetric::Loudness))
                .filter(|v| v.is_finite()),
            lra: self
                .ebu
                .has_loudness_range()
                .then(|| self.ebu.loudness_range_cached().ok())
                .flatten()
                .filter(|_| metric_rate_supported(self.ebu.rate(), RateMetric::Loudness))
                .filter(|v| v.is_finite()),
            max_true_peak: self.session_true_peak_dbtp(),
            layout: Some(self.layout),
        }
    }
}
