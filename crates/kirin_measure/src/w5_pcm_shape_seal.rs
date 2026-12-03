//! Exact, narrow constant-gain evidence for complete, Meter-consumed PCM. Only one-way seals
//! leave this worker; no audio samples or readable amplitude data are published or persisted.
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::collections::VecDeque;

#[derive(Clone, Copy, Debug, Deserialize, PartialEq, Eq, Serialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct ShapeSeal {
    digest: [u8; 32],
    negative: bool,
}

#[derive(Clone, Copy, Debug, Deserialize, PartialEq, Eq, Serialize)]
#[serde(deny_unknown_fields)]
pub(crate) struct PcmWindowSeal {
    current: ShapeSeal,
    earlier: Option<ShapeSeal>,
}

impl PcmWindowSeal {
    /// A missing neighbor or an altered/ambiguous waveform is not evidence against the host.
    /// Equal seals establish the exact zero-residual case of the normalized gain equation;
    /// nonzero residual, including quantization or a nonlinear FX, is deliberately neutral.
    pub(crate) fn contradicts(self, post: Self) -> bool {
        if self.current.digest == post.current.digest {
            return false;
        }
        match (self.earlier, post.earlier) {
            (Some(a), Some(b)) => (a == post.current) != (b == self.current),
            _ => false,
        }
    }
}

#[derive(Clone, Copy)]
struct Part {
    odd: u32,
    exp: i16,
    negative: bool,
}

fn sample(value: f64) -> Option<Option<Part>> {
    if !value.is_finite() || (value as f32) as f64 != value {
        return None; // this witness may only describe originally received float PCM
    }
    let bits = (value as f32).to_bits();
    let stored_exp = ((bits >> 23) & 255) as i16;
    let base = (bits & 0x7f_ffff) | if stored_exp == 0 { 0 } else { 1 << 23 };
    if base == 0 {
        return Some(None);
    }
    let trailing = base.trailing_zeros();
    Some(Some(Part {
        odd: base >> trailing,
        exp: (stored_exp.max(1) - 150) + trailing as i16,
        negative: bits >> 31 != 0,
    }))
}

fn common(mut a: u32, mut b: u32) -> u32 {
    while b != 0 {
        (a, b) = (b, a % b);
    }
    a
}

fn absorb_ratio(hash: &mut Sha256, top: Part, bottom: Part) {
    let divisor = common(top.odd, bottom.odd);
    let mut ratio = [0_u8; 11];
    ratio[..4].copy_from_slice(&(top.odd / divisor).to_le_bytes());
    ratio[4..8].copy_from_slice(&(bottom.odd / divisor).to_le_bytes());
    ratio[8..10].copy_from_slice(&(top.exp - bottom.exp).to_le_bytes());
    ratio[10] = u8::from(top.negative != bottom.negative);
    hash.update(ratio);
}

#[derive(Clone, Copy)]
struct Cell {
    digest: [u8; 32],
    first: Option<Part>,
    squared: f64,
    samples: usize,
}

fn cell(samples: impl Iterator<Item = f64>) -> Option<Cell> {
    let mut hash = Sha256::new();
    let mut first = None;
    let mut squared = 0.0;
    let mut len = 0;
    for raw in samples {
        squared += raw * raw;
        len += 1;
        if let Some(value) = sample(raw)? {
            hash.update([1]);
            absorb_ratio(&mut hash, value, *first.get_or_insert(value));
        } else {
            hash.update([0]);
        }
    }
    Some(Cell {
        digest: hash.finalize().into(),
        first,
        squared,
        samples: len,
    })
}

#[derive(Default)]
pub(crate) struct CellSeals {
    history: VecDeque<(Cell, Option<Cell>)>,
    last_frame: Option<[f64; 2]>,
    channels: usize,
}

impl CellSeals {
    pub(crate) fn clear(&mut self) {
        self.history.clear();
        self.last_frame = None;
        self.channels = 0;
    }

    // Only the preceding, actually consumed FRAME; never count this partial cell as a cell.
    pub(crate) fn seed_adjacent(&mut self, frame: &[f64]) {
        self.clear();
        if !(1..=2).contains(&frame.len()) {
            return;
        }
        self.channels = frame.len();
        let mut tail = [0.0; 2];
        tail[..frame.len()].copy_from_slice(frame);
        self.last_frame = Some(tail);
    }

    pub(crate) fn push(&mut self, samples: &[f64], channels: usize) {
        if !(1..=2).contains(&channels)
            || samples.len() < channels
            || !samples.len().is_multiple_of(channels)
        {
            self.clear();
            return;
        }
        if self.channels != channels {
            self.clear();
            self.channels = channels;
        }
        let Some(current) = cell(samples.iter().copied()) else {
            self.clear();
            return;
        };
        let earlier = self.last_frame.and_then(|last| {
            cell(
                last[..channels]
                    .iter()
                    .copied()
                    .chain(samples[..samples.len() - channels].iter().copied()),
            )
        });
        let mut tail = [0.0; 2];
        tail[..channels].copy_from_slice(&samples[samples.len() - channels..]);
        self.last_frame = Some(tail);
        if self.history.len() == 30 {
            self.history.pop_front();
        }
        self.history.push_back((current, earlier));
    }

    pub(crate) fn seal(&self, cells: usize) -> Option<PcmWindowSeal> {
        if !matches!(cells, 4 | 30) || self.history.len() < cells {
            return None;
        }
        let tail = || self.history.iter().skip(self.history.len() - cells);
        let normal = combine(tail().map(|x| Some(x.0)))?;
        Some(PcmWindowSeal {
            current: normal,
            earlier: combine(tail().map(|x| x.1)),
        })
    }
}

fn combine(cells: impl Iterator<Item = Option<Cell>>) -> Option<ShapeSeal> {
    let mut hash = Sha256::new();
    let mut first = None;
    let mut squared = 0.0;
    let mut samples = 0;
    for cell in cells {
        let cell = cell?;
        squared += cell.squared;
        samples += cell.samples;
        hash.update((cell.samples as u64).to_le_bytes());
        hash.update(cell.digest);
        if let Some(anchor) = cell.first {
            // Window-wide scale, not merely one unrelated fitted gain per cell.
            hash.update([1]);
            absorb_ratio(&mut hash, anchor, *first.get_or_insert(anchor));
        } else {
            hash.update([0]);
        }
    }
    let anchor = first?;
    (squared >= (samples as f64) * 3.0e-4_f64.powi(2)).then(|| ShapeSeal {
        digest: hash.finalize().into(),
        negative: anchor.negative,
    })
}

#[cfg(test)]
#[path = "w5_pcm_shape_seal_tests.rs"]
mod tests;
