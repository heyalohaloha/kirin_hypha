//! The audible sample timeline, independent of any project publication grid.
//!
//! Above 48 kHz LUFS-S is read through the BS.1770-6 low-pass, `delay` frames late, so the True
//! Peak side of PSR is delayed by the same count: at frame t both cover input (t - 3 s - delay,
//! t - delay]. Cells end on the 1 ms grid and, when delayed, also `delay` frames before it.
//! Up to 48 kHz `delay` is 0 and nothing differs.

/// Cells that have ended but are still newer than the window: `delay` is about 1.56 ms and the
/// two grids give at most two cells per ms.
const WAITING: usize = 8;
#[derive(Debug)]
pub(super) struct PsrWindow {
    /// At most 3001 complete 1 ms cells overlap a 3 s window (twice that with the second,
    /// delayed grid). A partial current cell is kept in pending_peak, not another deque entry.
    peaks: Box<[(u64, f64)]>,
    head: usize,
    len: usize,
    width: u64,
    rate: u64,
    frames: u64,
    cell: u64,
    pending_peak: f64,
    delay: u64,
    /// Number of the next 1 ms boundary that the delayed grid looks `delay` frames before.
    early: u64,
    waiting: [(u64, f64); WAITING],
    waiting_head: usize,
    waiting_len: usize,
}
impl PsrWindow {
    pub(super) fn new(sample_rate: u32) -> Self {
        let supported =
            crate::engine::metric_rate_supported(sample_rate, crate::engine::RateMetric::Psr);
        let width = if supported {
            3 * u64::from(sample_rate)
        } else {
            0
        };
        // Linear phase: half the order of the low-pass, none at 48 kHz and below.
        let delay = (ebur128::loudness_lowpass_coefficients(sample_rate).len() / 2) as u64;
        let cells = match (width, delay) {
            (0, _) => 1,
            (_, 0) => 3001,
            _ => 6004,
        };
        let mut window = Self {
            peaks: vec![(0, 0.); cells].into_boxed_slice(),
            head: 0,
            len: 0,
            width,
            rate: u64::from(sample_rate),
            frames: 0,
            cell: 0,
            pending_peak: 0.,
            delay,
            early: 0,
            waiting: [(0, 0.); WAITING],
            waiting_head: 0,
            waiting_len: 0,
        };
        window.clear();
        window
    }
    pub(super) fn clear(&mut self) {
        self.frames = 0;
        self.cell = 0;
        self.pending_peak = 0.;
        self.head = 0;
        self.len = 0;
        self.waiting_head = 0;
        self.waiting_len = 0;
        // The first 1 ms boundary that lies more than `delay` frames after the start.
        self.early = 1;
        while self.delay > 0 && self.grid(self.early) <= self.delay {
            self.early += 1;
        }
    }
    /// Frame of the n-th 1 ms boundary.
    fn grid(&self, n: u64) -> u64 {
        // Exact rational rate/1000; at 44.1k the ten cells of 10ms are
        // 44/45 frames and total 441. No accumulated rounding.
        (u128::from(n) * u128::from(self.rate) / 1000).min(u128::from(u64::MAX)) as u64
    }
    fn cell_end(&self) -> u64 {
        let on_time = self.grid(self.cell.saturating_add(1));
        if self.delay == 0 {
            return on_time;
        }
        on_time.min(self.grid(self.early) - self.delay)
    }
    pub(super) fn frames_to_boundary(&self, maximum: usize) -> usize {
        if self.width == 0 {
            return maximum;
        }
        maximum.min(self.cell_end().saturating_sub(self.frames).max(1) as usize)
    }
    pub(super) fn observe_chunk(&mut self, peak: f64, valid: bool, frames: u64) {
        if self.width == 0 || frames == 0 {
            return;
        }
        if !valid || !peak.is_finite() || peak < 0. {
            self.clear();
            return;
        }
        let Some(end) = self.frames.checked_add(frames) else {
            self.clear();
            return;
        };
        let boundary = self.cell_end();
        // Worker always splits submission at this exact audio boundary.
        if end > boundary {
            self.clear();
            return;
        }
        self.frames = end;
        let cutoff = end.saturating_sub(self.width + self.delay);
        while self.len > 0 && self.peaks[self.head].0 <= cutoff {
            self.head = (self.head + 1) % self.peaks.len();
            self.len -= 1;
        }
        self.pending_peak = self.pending_peak.max(peak);
        if end == boundary {
            if self.waiting_len == WAITING {
                self.clear();
                return;
            }
            self.waiting[(self.waiting_head + self.waiting_len) % WAITING] =
                (end, self.pending_peak);
            self.waiting_len += 1;
            self.pending_peak = 0.;
            if end == self.grid(self.cell.saturating_add(1)) {
                self.cell += 1;
            }
            if self.delay > 0 && end == self.grid(self.early) - self.delay {
                self.early += 1;
            }
        }
        // Cells enter the window once the low-passed S has reached their end.
        while self.waiting_len > 0 && self.waiting[self.waiting_head].0 + self.delay <= end {
            let (cell_end, cell_peak) = self.waiting[self.waiting_head];
            self.waiting_head = (self.waiting_head + 1) % WAITING;
            self.waiting_len -= 1;
            while self.len > 0
                && self.peaks[(self.head + self.len - 1) % self.peaks.len()].1 <= cell_peak
            {
                self.len -= 1;
            }
            // No growth or overwrite of an in-window peak.
            if self.len == self.peaks.len() {
                self.clear();
                return;
            }
            let at = (self.head + self.len) % self.peaks.len();
            self.peaks[at] = (cell_end, cell_peak);
            self.len += 1;
        }
    }
    pub(super) fn value(&self, short_term: Option<f64>) -> Option<f64> {
        if self.width == 0 || self.frames < self.width {
            return None;
        }
        let s = short_term.filter(|s| s.is_finite())?;
        let in_window = if self.len > 0 {
            self.peaks[self.head].1
        } else {
            0.
        };
        // The unfinished cell is newer than the delayed window.
        let peak = if self.delay == 0 {
            in_window.max(self.pending_peak)
        } else {
            in_window
        };
        // S と同じ線。補間の尾だけが残る窓のピークからは値を作らない。
        (peak > 0.)
            .then(|| 20. * peak.log10())
            .filter(|db| *db > super::TP_VALID_FLOOR_DBTP)
            .map(|db| db - s)
            .filter(|v| v.is_finite())
    }
}
#[cfg(test)]
mod tests {
    use super::*;
    fn feed(p: &mut PsrWindow, peak: f64, mut frames: u64) {
        while frames > 0 {
            let n = p.frames_to_boundary(frames as usize) as u64;
            p.observe_chunk(peak, true, n);
            frames -= n;
        }
    }
    #[test]
    fn a_window_peak_at_or_below_the_true_peak_floor_gives_no_value() {
        for (peak, shown) in [(1e-12, false), (1e-5, false), (1.01e-5, true), (0.5, true)] {
            let mut p = PsrWindow::new(48_000);
            feed(&mut p, peak, 3 * 48_000);
            assert_eq!(p.value(Some(-99.)).is_some(), shown, "{peak}");
        }
    }
    #[test]
    fn one_ms_cells_keep_exact_normal_grid_and_explicit_missing_only() {
        for sr in [44100u32, 48000, 88200, 96000, 176400, 192000] {
            let mut p = PsrWindow::new(sr);
            let hop = u64::from(sr) / 10;
            for tick in 0..30 {
                feed(&mut p, if tick == 0 { 0.5 } else { 0.01 }, hop);
                if tick < 29 {
                    assert_eq!(p.value(Some(-20.)), None);
                }
            }
            let old = 20. + 20. * 0.5_f64.log10();
            assert_eq!(p.value(Some(-20.)).unwrap().to_bits(), old.to_bits());
            feed(&mut p, 0.01, hop);
            if p.delay > 0 {
                // The delayed window still holds the last `delay` frames of the first 100 ms.
                assert_eq!(p.value(Some(-20.)).unwrap().to_bits(), old.to_bits());
                feed(&mut p, 0.01, hop);
            }
            assert!((p.value(Some(-20.)).unwrap() + 20.).abs() < 1e-12);
            let capacity = p.peaks.len();
            p.clear();
            for n in 0..3 * sr {
                // Every sample can be a project edge. Still one ms cell.
                feed(&mut p, 1. - f64::from(n) / (3. * f64::from(sr) + 1.), 1);
            }
            assert!(p.len <= if p.delay == 0 { 3001 } else { 6002 });
            assert_eq!(p.peaks.len(), capacity);
            p.observe_chunk(f64::NAN, false, 1);
            assert!(p.value(Some(-20.)).is_none());
        }
    }

    /// One loud frame moved one sample at a time over both edges of the window.
    #[test]
    fn the_delayed_window_is_exact_to_the_sample_at_both_edges() {
        for sr in [48_000u64, 88_200, 96_000, 176_400, 192_000] {
            let mut p = PsrWindow::new(sr as u32);
            let (end, width, delay) = (4 * sr, 3 * sr, p.delay);
            assert_eq!(delay > 0, sr > 48_000);
            let span = sr / 200;
            for edge in [end - delay, end - width - delay] {
                // Every frame near the edge itself, then coarser out to 5 ms.
                let near = edge - 3..edge + 3;
                for n in (edge - span..edge + span).step_by(7).chain(near) {
                    if n >= end {
                        continue;
                    }
                    p.clear();
                    feed(&mut p, 0.01, n);
                    feed(&mut p, 0.5, 1);
                    feed(&mut p, 0.01, end - n - 1);
                    let inside = n >= end - width - delay && n < end - delay;
                    let peak: f64 = if inside { 0.5 } else { 0.01 };
                    let expected = 20. * peak.log10() + 20.;
                    assert_eq!(
                        p.value(Some(-20.)).unwrap().to_bits(),
                        expected.to_bits(),
                        "{sr} {n}"
                    );
                }
            }
        }
    }
}
