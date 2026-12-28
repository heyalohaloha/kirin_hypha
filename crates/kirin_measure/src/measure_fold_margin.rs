//! Shared non-RT FOLD playback/reading contract. The f32 period is unchanged.
use std::ops::Range;
pub const FFT_FRAMES: usize = 8192;
pub const DWELLS: usize = 16;
pub fn margins(rate: u32) -> Option<(usize, usize)> {
    if !(8000..=384000).contains(&rate) {
        return None;
    }
    Some(((3 * rate).div_ceil(20) as usize, rate.div_ceil(10) as usize))
}
pub fn dwell_frames(rate: u32) -> Option<usize> {
    let (lead, tail) = margins(rate)?;
    Some(lead + FFT_FRAMES + tail)
}
pub fn read_window(rate: u32, slot: usize) -> Option<Range<usize>> {
    if slot >= DWELLS {
        return None;
    }
    let (lead, _) = margins(rate)?;
    let start = slot * dwell_frames(rate)? + lead;
    Some(start..start + FFT_FRAMES)
}
/// The repeated period is phase-aligned at the exact read window, so the
/// existing exact PRE identity comparison applies to those 8192 samples.
pub fn append_period(data: &mut Vec<f32>, period: &[f32], rate: u32) -> Option<()> {
    if period.len() != FFT_FRAMES {
        return None;
    }
    let (lead, _) = margins(rate)?;
    let total = dwell_frames(rate)?;
    let shift = (FFT_FRAMES - lead % FFT_FRAMES) % FFT_FRAMES;
    data.extend((0..total).map(|i| period[(i + shift) % FFT_FRAMES]));
    Some(())
}
/// Old saved values are immutable; readers can identify their previous
/// measurement method from the existing frame count without a new schema.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum ReadMethod {
    LegacyNoMargins,
    SettledMargins,
}
pub fn method(rate: u32, frames: usize) -> Option<ReadMethod> {
    if frames == FFT_FRAMES * DWELLS {
        return Some(ReadMethod::LegacyNoMargins);
    }
    (frames == dwell_frames(rate)? * DWELLS).then_some(ReadMethod::SettledMargins)
}

#[cfg(test)]
#[path = "measure_fold_margin_tests.rs"]
mod tests;
