//! Timing evidence carried by each complete 100 ms TIME cell (B17).
//!
//! The Meter Session computes this on the measurement thread from the PCM the meter already
//! consumed; the audio thread is not involved. It is evidence for an unreported delay between
//! PRE and POST only. It is never displayed and never replaces a measured value.

use serde::{Deserialize, Deserializer, Serialize, Serializer};

/// One cell is divided into this many equal spans (5 ms at every supported sample rate).
pub const PAIR_TIMING_BINS: usize = 20;
/// Mean-square floor of the level code: -120 dBFS. Code 1 is the floor, 255 is +7 dBFS.
const FLOOR_DB: f64 = -120.0;

/// `level[i]` is the RMS of span `i` in 0.5 dB steps (`1..=255`); all zero means "absent".
/// `peak` is the frame offset, inside the cell, of the largest absolute sample.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct PairTiming {
    level: [u8; PAIR_TIMING_BINS],
    peak: Option<u32>,
}

impl PairTiming {
    /// `interleaved` is one complete cell. Fewer frames than spans cannot carry the evidence.
    pub fn measure(interleaved: &[f64], channels: usize) -> Self {
        let frames = interleaved.len().checked_div(channels).unwrap_or(0);
        if frames < PAIR_TIMING_BINS || interleaved.len() != frames * channels {
            return Self::default();
        }
        let mut level = [0_u8; PAIR_TIMING_BINS];
        let mut largest = 0.0_f64;
        let mut peak = None;
        for (bin, code) in level.iter_mut().enumerate() {
            let start = bin * frames / PAIR_TIMING_BINS;
            let end = (bin + 1) * frames / PAIR_TIMING_BINS;
            let mut sum = 0.0_f64;
            for frame in start..end {
                for sample in &interleaved[frame * channels..(frame + 1) * channels] {
                    sum += sample * sample;
                    if sample.abs() > largest {
                        largest = sample.abs();
                        peak = u32::try_from(frame).ok();
                    }
                }
            }
            *code = level_code(sum / ((end - start) * channels) as f64);
        }
        Self { level, peak }
    }

    pub fn is_absent(&self) -> bool {
        self.level[0] == 0
    }

    /// Either every span is measured or none is; a partial fingerprint is not evidence.
    pub fn valid(&self) -> bool {
        if self.is_absent() {
            self.peak.is_none() && self.level.iter().all(|code| *code == 0)
        } else {
            self.level.iter().all(|code| *code != 0)
        }
    }

    /// The 20 level codes, or `None` when the producer did not measure this cell.
    pub fn levels(&self) -> Option<&[u8; PAIR_TIMING_BINS]> {
        (!self.is_absent() && self.valid()).then_some(&self.level)
    }

    pub fn peak_frame(&self) -> Option<u32> {
        self.peak.filter(|_| !self.is_absent())
    }

    /// Only interior codes can constrain a timing comparison. Codes 1 and
    /// 255 are censored at the floor/ceiling, not measurements of that
    /// centre. Preserve their raw bytes for old readers and diagnostics.
    /// None means no fingerprint can prove a time relation for this cell.
    pub fn alignment_levels(&self) -> Option<[Option<f64>; PAIR_TIMING_BINS]> {
        let codes = self.levels()?;
        let values = std::array::from_fn(|i| alignment_mean_square(codes[i]));
        values.iter().any(Option::is_some).then_some(values)
    }

    /// A peak in a censored span cannot donate a timing mark either. Frame
    /// count is the observed cell's own sample count (not a guessed rate).
    pub fn alignment_peak_frame(&self, frames: usize) -> Option<u32> {
        if frames < PAIR_TIMING_BINS {
            return None;
        }
        let peak = self.peak_frame()?;
        let offset = usize::try_from(peak).ok()?;
        if offset >= frames {
            return None;
        }
        let bin = ((offset + 1).checked_mul(PAIR_TIMING_BINS)? - 1) / frames;
        alignment_mean_square(*self.levels()?.get(bin)?).map(|_| peak)
    }
}

/// 0.5 dB steps above -120 dBFS, saturating at both ends. Never returns 0.
pub fn level_code(mean_square: f64) -> u8 {
    let db = if mean_square > 0.0 {
        (10.0 * mean_square.log10()).max(FLOOR_DB)
    } else {
        FLOOR_DB
    };
    let steps = ((db - FLOOR_DB) * 2.0).round();
    if steps.is_finite() {
        steps.clamp(0.0, 254.0) as u8 + 1
    } else {
        1
    }
}

/// Mean square that a level code stands for (the centre of its 0.5 dB step).
pub fn code_mean_square(code: u8) -> f64 {
    10.0_f64.powf((FLOOR_DB + f64::from(code.max(1) - 1) / 2.0) / 10.0)
}

/// Timing evidence only. Do not interpret the censored lower or upper code
/// as an observed power, or pass a reconstructed value to LEVEL/SOUND/OS.
pub fn alignment_mean_square(code: u8) -> Option<f64> {
    (2..=254).contains(&code).then(|| code_mean_square(code))
}

#[derive(Serialize, Deserialize)]
struct Wire {
    /// 40 lower-case hexadecimal digits: one byte per span.
    level: String,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    peak: Option<u32>,
}

impl Serialize for PairTiming {
    fn serialize<S: Serializer>(&self, output: S) -> Result<S::Ok, S::Error> {
        use std::fmt::Write;
        let mut level = String::with_capacity(PAIR_TIMING_BINS * 2);
        for code in self.level {
            let _ = write!(level, "{code:02x}");
        }
        Wire {
            level,
            peak: self.peak,
        }
        .serialize(output)
    }
}

impl<'de> Deserialize<'de> for PairTiming {
    /// A malformed fingerprint is absent evidence, not authority and not a decode failure of
    /// the measured values beside it.
    fn deserialize<D: Deserializer<'de>>(input: D) -> Result<Self, D::Error> {
        let wire = Option::<Wire>::deserialize(input)?;
        Ok(wire.and_then(decode).unwrap_or_default())
    }
}

fn decode(wire: Wire) -> Option<PairTiming> {
    let digits = wire.level.as_bytes();
    if digits.len() != PAIR_TIMING_BINS * 2 || !digits.is_ascii() {
        return None;
    }
    let mut level = [0_u8; PAIR_TIMING_BINS];
    for (code, pair) in level.iter_mut().zip(digits.as_chunks::<2>().0) {
        *code = u8::from_str_radix(std::str::from_utf8(pair).ok()?, 16).ok()?;
    }
    level.iter().all(|code| *code != 0).then_some(PairTiming {
        level,
        peak: wire.peak,
    })
}

#[cfg(test)]
#[path = "pair_timing_tests.rs"]
mod tests;
