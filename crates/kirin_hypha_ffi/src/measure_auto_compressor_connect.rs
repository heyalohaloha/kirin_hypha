//! Existing AUTO result only; a Journey discards all these rows when it ends.
use super::ResultPoint;
use crate::measure_display_ffi::recipes::compressor;

#[derive(Clone, Default)]
pub(crate) struct Compressor {
    rows: [Option<(f64, f64)>; 15], // -42 to 0 dBFS at the smallest existing 3 dB spacing
    invalid: bool,
    finished: bool,
    fitted: bool,
    contains_near_static: bool,
}
impl Compressor {
    pub(crate) fn accept(&mut self, p: &mut ResultPoint) {
        if p.kind == 21 {
            // An opposite gain direction keeps its times but no compressor names.
            if self.fitted && p.levels[1][4] < f64::from(compressor::NOT_COMPRESSING) {
                p.levels[1][4] += 4.; // named timing rows, two shape bits
            }
            return;
        }
        if p.kind != 12 || self.finished || p.levels[2][3] == 1. {
            return;
        }
        let x = p.peak;
        let index = ((x + 42.) / 3.) as usize;
        if !p.measured_input.is_finite()
            || (p.measured_input - x).abs() > 1.
            || !p.value.is_finite()
            || !(-42. ..=0.).contains(&x)
            || p.levels[2][4] != 0.
            || index as f64 * 3. - 42. != x
            || self.rows[index].is_some()
        {
            self.invalid = true;
        } else {
            self.rows[index] = Some((p.measured_input, p.value));
            self.contains_near_static |= p.qualifier & 5 == 5;
        }
        if x != 0. {
            return;
        }
        self.finished = true;
        let full = self
            .rows
            .iter()
            .enumerate()
            .all(|(n, v)| v.is_some() == (n >= 2));
        let quick = self
            .rows
            .iter()
            .enumerate()
            .all(|(n, v)| v.is_some() == (n % 2 == 0));
        p.levels[1][4] = if self.invalid || !(full || quick) {
            1.
        } else {
            2.
        };
        if p.levels[1][4] != 2. {
            return;
        }
        let values = self.rows.into_iter().flatten().collect::<Vec<_>>();
        let estimate = compressor::fit(&values, if full { 3. } else { 6. });
        if let (Some(threshold), Some(ratio)) = (estimate.threshold, estimate.ratio) {
            self.fitted = true;
            if self.contains_near_static {
                p.qualifier |= 2; // reference fit, not a device setting or a steady fit
            }
            p.levels[1] = [
                threshold,
                (ratio * 100.).round() / 100.,
                estimate.knee.unwrap_or_default(),
                if estimate.knee.is_some() { 1. } else { 0. },
                3.,
            ];
        }
    }
}

#[cfg(test)]
#[path = "measure_auto_compressor_connect_tests.rs"]
mod tests;
