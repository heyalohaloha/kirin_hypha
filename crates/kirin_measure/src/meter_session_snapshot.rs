use super::*;

impl MeterSession {
    pub fn snapshot(&self) -> MeterSessionSnapshot {
        MeterSessionSnapshot {
            generation: self.generation,
            state: self.state,
            sample_rate: self.sample_rate,
            active_frames: self.active_frames,
            observed_frames: self.stopped_ebu_cutoff.unwrap_or(self.observed_frames),
            run_max_lufs_s: self.active_run_max_lufs_s(),
            continuous_observed_frames: self.current_contiguous_observed_frames(),
            current: self.current.clone(),
            maximum: self.maximum.clone(),
            max_lufs_m: self.max_lufs_m,
            summary: self.summary,
            plr: self
                .summary
                .max_true_peak
                .zip(self.summary.lufs_i)
                .map(|(peak, integrated)| peak - integrated)
                .filter(|value| value.is_finite()),
            song_psr: self
                .song_psr_at_max_s
                .map(|(_, psr)| psr)
                .filter(|value| value.is_finite()),
            stereo: self.stereo.snapshot(),
            layout: self.layout,
            measurement_epoch: self.measurement_epoch,
            stop_tail: self.stop_tail(),
        }
    }
}

pub(super) fn update_song_psr(
    saved: &mut Option<(f64, f64)>,
    short: Option<f64>,
    psr: Option<f64>,
) {
    if let Some((s, p)) = short
        .zip(psr)
        .filter(|(s, p)| s.is_finite() && p.is_finite())
    {
        if saved.is_none_or(|(old, _)| s > old) {
            *saved = Some((s, p));
        }
    }
}
#[cfg(test)]
mod psr_song_tests {
    use super::*;
    #[test]
    fn n1825_song_updates_the_exact_window_pair_and_keeps_first_tie() {
        let mut saved = None;
        update_song_psr(&mut saved, Some(-10.), Some(8.));
        update_song_psr(&mut saved, Some(-10.), Some(12.));
        assert_eq!(saved, Some((-10., 8.)));
        update_song_psr(&mut saved, Some(-9.), Some(4.));
        assert_eq!(saved, Some((-9., 4.)));
        update_song_psr(&mut saved, Some(-12.), Some(30.));
        update_song_psr(&mut saved, Some(-1.), None);
        assert_eq!(saved, Some((-9., 4.)));
    }
}
