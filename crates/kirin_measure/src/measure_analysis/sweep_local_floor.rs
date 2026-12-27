//! The floor of one window of the linear part at its own frequencies.
use super::*;
use crate::measure_offline::{decay, time_response};

impl OrderFloor {
    /// The most that noise (ten times it, as for every fundamental) and the
    /// fixed lines of the quiet output can put into |sum w h e^-iwj| between two
    /// frequencies, for a window `(sum, sum of squares, length)` that rises once
    /// and falls once. None without a quiet output to read the lines from.
    pub(in crate::measure_probe_response) fn limit(
        &self,
        (sum, power, len): (f64, f64, usize),
        low_hz: f64,
        high_hz: f64,
        fs: f64,
        limit: f64,
    ) -> Option<f64> {
        if self.anywhere > 0. {
            return None;
        }
        let n = RESPONSE_FRAMES as usize;
        let bin = fs / n as f64;
        let lobe = 3. * fs / len as f64;
        let low = ((low_hz - lobe).max(RESPONSE_SWEEP_START_HZ) / bin).ceil() as usize;
        let high = ((high_hz + lobe).min(limit) / bin).floor() as usize;
        let weakest = self.excitation.get(low..=high).map_or(0., |band| {
            band.iter().copied().fold(f64::INFINITY, f64::min)
        });
        if !(weakest > 0. && weakest.is_finite()) {
            return Some(f64::INFINITY);
        }
        // |W(d)| of such a window is at most sum w, and at most 1/|sin(pi d/fs)|.
        let lines: f64 = self
            .lines
            .iter()
            .map(|&(hz, amplitude)| {
                let g = (hz / bin) as usize;
                let excited = self.excitation.get(g..=g + 1).map_or(0., |band| {
                    band.iter().copied().fold(f64::INFINITY, f64::min)
                });
                let weight = Separated::band_weight(hz, limit);
                if weight == 0. {
                    return 0.;
                }
                let apart = (low_hz - hz).max(hz - high_hz).max(0.);
                let reach = (PI * apart / fs).sin().abs().recip().min(sum);
                amplitude * reach * weight / excited
            })
            .sum();
        let random = 10. * self.noise * (power / n as f64).sqrt() / weakest;
        Some(random + (ROUNDING * sum / weakest + lines) / n as f64)
    }
}

/// A later value of a flat path's own ringing is never the path's.
const OVER_IDEAL_DB: f64 = 20.;
/// A time to -60 dB says something about the path only when it is clearly
/// longer than the analysis alone takes.
const OVER_IDEAL_TIME: f64 = 2.;

impl Separated {
    /// The flat path's long record, its peak moved to `peak`. None while the
    /// floor of each window is not known: then the common bound stands alone.
    pub(in crate::measure_probe_response::log_sweep) fn flat_record(
        &self,
        peak: usize,
    ) -> Option<Vec<f64>> {
        self.reference_floor.as_ref().filter(|f| f.anywhere == 0.)?;
        let flat = self.ideal()?.trace_linear;
        let top = (0..flat.len()).max_by(|&a, &b| flat[a].abs().total_cmp(&flat[b].abs()))?;
        Some(
            (0..flat.len())
                .map(|i| {
                    (i + top)
                        .checked_sub(peak)
                        .and_then(|j| flat.get(j).copied())
                        .unwrap_or(0.)
                })
                .collect(),
        )
    }

    /// Observed decay by band, from the linear section after the arrival.
    pub(in crate::measure_probe_response::log_sweep) fn decay_bands(
        &self,
        peak: usize,
        flat: Option<&[f64]>,
    ) -> Vec<decay::ObservedBand> {
        let read = |record: &[f64], local: decay::WindowFloor<'_>, bound| {
            record
                .get(peak..self.linear.len())
                .and_then(|h| decay::observed_bands(h, self.fs, self.limit, bound, local))
        };
        let mut bands = read(
            &self.linear,
            &|w, lo, hi| self.local_limit(w, lo, hi),
            self.tolerance,
        )
        .unwrap_or_default();
        let Some(flat) = flat.and_then(|f| read(f, &|_, _, _| Some(0.), 1e-30)) else {
            return bands;
        };
        for band in &mut bands {
            let Some(own) = flat.iter().find(|b| b.center_hz == band.center_hz) else {
                continue;
            };
            for (value, ringing) in band.remaining_db.iter_mut().zip(&own.remaining_db).skip(1) {
                if value
                    .zip(*ringing)
                    .is_some_and(|(v, g)| v <= g + OVER_IDEAL_DB)
                {
                    *value = None;
                }
            }
        }
        bands.retain(|b| b.remaining_db.iter().flatten().count() >= 2);
        bands
    }

    /// The time to -60 dB, or None where the analysis itself takes about as long.
    pub(in crate::measure_probe_response::log_sweep) fn path_decay(
        &self,
        seconds: f64,
        flat: Option<&[f64]>,
    ) -> Option<f64> {
        let Some(flat) = flat else {
            return Some(seconds);
        };
        let hold = (self.fs * 0.001).ceil() as usize;
        let own = time_response::impulse_response(flat, self.fs, hold).ok()?;
        (seconds > OVER_IDEAL_TIME * own.decay_seconds?).then_some(seconds)
    }
}
