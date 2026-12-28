//! The causal linear response of one take on the native FFT grid.
use super::{added, dense, Separated, Take, FREQ, PI, RESPONSE_FRAMES};

impl Separated {
    /// Read the causal complex ratio on the native FFT grid. The dense
    /// view uses the same record and operator at display frequencies.
    pub fn linear_response(&self, take: &mut Take) -> Option<()> {
        let n = RESPONSE_FRAMES as usize;
        if self.fs != f64::from(take.rate)
            || self.owner != take.ticket
            || self.receipt != take.capture_id
            || self.reference != take.source_digest
            || self.basis != take.basis
            || take.bins.len() != n / 2 + 1
        {
            return None;
        }
        let record = self.record.as_ref()?;
        let grid = record.grid(n)?;
        let mut previous: Option<f64> = None;
        for (bin, value) in take.bins.iter_mut().zip(grid) {
            bin.group_delay_seconds = None;
            let Some((h, delay)) =
                value.filter(|_| bin.gain_db.is_some() && bin.phase_radians.is_some())
            else {
                bin.gain_db = None;
                bin.phase_radians = None;
                previous = None;
                continue;
            };
            let mut phi = h.arg();
            if let Some(prev) = previous {
                phi += ((prev - phi) / (2. * PI)).round() * 2. * PI;
                if crate::measure_probe_response::ambiguous_phase_edge(prev, phi) {
                    bin.phase_radians = None;
                    previous = None;
                    continue;
                }
            }
            bin.gain_db = Some(20. * h.norm().log10());
            bin.phase_radians = Some(phi);
            bin.group_delay_seconds = Some(delay);
            previous = Some(phi);
        }
        let df = self.fs / n as f64;
        let windows = record.apertures();
        for i in 0..FREQ.len() {
            let native = |j: usize| (FREQ[j] / df).round() * df;
            take.legacy_tail_cut[i] =
                self.tail_native.get((native(i) / df).round() as usize) != Some(&Some(false));
            take.legacy_resolved[i] = !take.legacy_tail_cut[i]
                && windows.as_ref().and_then(|windows| {
                    record.resolved(
                        windows,
                        native(i),
                        [
                            native(i.saturating_sub(1)),
                            native((i + 1).min(FREQ.len() - 1)),
                        ],
                    )
                }) == Some(true);
        }
        take.added = added::read(
            record,
            &take.bins,
            self.fs,
            self.limit,
            &self.tail_added,
            &take.legacy_tail_cut,
        );
        // The exact dense curve owns its own 241-point witnesses. Only after
        // reading it, mask the legacy curve's native points and intervals.
        take.dense = dense::from_record(record, &take.bins, self.fs, &self.tail_dense);
        let indexes = FREQ.map(|f| (f / df).round() as usize);
        let flags = take.legacy_tail_cut;
        let bins = &mut take.bins;
        let mut clear = |k: usize| {
            if let Some(b) = bins.get_mut(k) {
                b.gain_db = None;
                b.phase_radians = None;
                b.group_delay_seconds = None;
            }
        };
        for (i, &k) in indexes.iter().enumerate() {
            if flags[i] {
                clear(k);
            }
        }
        for i in 0..indexes.len() - 1 {
            if flags[i] || flags[i + 1] {
                for k in indexes[i] + 1..indexes[i + 1] {
                    clear(k);
                }
            }
        }
        Some(())
    }
}
