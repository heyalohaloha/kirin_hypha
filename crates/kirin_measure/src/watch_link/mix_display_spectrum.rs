//! Wire projection of a current, same-engine absolute Spectrum publication.
use super::base64;
use crate::spectrum::{
    SpectrumChannelMode, SpectrumFrame, SpectrumLayout, SpectrumScope, SPECTRUM_BAND_COUNT,
};
use crate::spectrum_runtime::WatchSpectrumFrames;
use serde::Serialize;

const FLOOR_DB: f32 = -120.0;
const STEP_DB: f32 = 0.5;

#[derive(PartialEq, Serialize)]
pub(in crate::watch_link) struct Spectrum {
    scope: &'static str,
    mode: &'static str,
    min_hz: f32,
    max_hz: f32,
    band_count: usize,
    step_db: f32,
    floor_db: f32,
    bands: String,
    #[serde(skip_serializing_if = "Option::is_none")]
    bands_side: Option<String>,
    approximate_below_hz: f32,
}

impl Spectrum {
    pub(in crate::watch_link) fn from_reference_bands(
        rate: u32,
        scope: u8,
        mode: u8,
        primary: &[f32],
        side: &[f32],
    ) -> Option<Self> {
        let scope = match scope {
            1 => SpectrumScope::Full,
            2 => SpectrumScope::Low,
            _ => return None,
        };
        let layout = SpectrumLayout::for_scope(rate, scope).ok()?;
        let scope = match scope {
            SpectrumScope::Full => "full",
            SpectrumScope::Low => "low",
        };
        let mode = match mode {
            1 => "lr",
            2 => "mid",
            3 => "side",
            4 => "mid_side",
            _ => return None,
        };
        let step = required_step(primary, side)?;
        Some(Self {
            scope,
            mode,
            min_hz: layout.min_hz,
            max_hz: layout.max_hz,
            band_count: SPECTRUM_BAND_COUNT,
            step_db: step,
            floor_db: FLOOR_DB,
            bands: encode_dbfs(primary, step),
            bands_side: (!side.is_empty()).then(|| encode_dbfs(side, step)),
            approximate_below_hz: layout.approximate_below_hz,
        })
    }

    pub(in crate::watch_link) fn from_frames(frames: &WatchSpectrumFrames) -> Option<Self> {
        let primary = &frames.primary;
        if !primary.has_valid_layout() {
            return None;
        }
        if frames
            .side
            .as_ref()
            .is_some_and(|side| !same_aperture(primary, side))
        {
            return None;
        }
        let step = required_step(
            &primary.dbfs,
            frames.side.as_ref().map_or(&[][..], |s| &s.dbfs[..]),
        )?;
        let bands_side = frames.side.as_ref().map(|side| encode_bands(side, step));
        let layout = SpectrumLayout::for_scope(primary.sample_rate, primary.scope).ok()?;
        Some(Self {
            scope: match primary.scope {
                SpectrumScope::Full => "full",
                SpectrumScope::Low => "low",
            },
            mode: if bands_side.is_some() {
                "mid_side"
            } else {
                match primary.channel_mode {
                    SpectrumChannelMode::Lr => "lr",
                    SpectrumChannelMode::Mid => "mid",
                    SpectrumChannelMode::Side => "side",
                }
            },
            min_hz: primary.min_hz,
            max_hz: primary.max_hz,
            band_count: SPECTRUM_BAND_COUNT,
            step_db: step,
            floor_db: FLOOR_DB,
            bands: encode_bands(primary, step),
            bands_side,
            approximate_below_hz: layout.approximate_below_hz,
        })
    }
}

fn same_aperture(mid: &SpectrumFrame, side: &SpectrumFrame) -> bool {
    mid.channel_mode == SpectrumChannelMode::Mid
        && side.channel_mode == SpectrumChannelMode::Side
        && mid.channels == 2
        && side.channels == 2
        && side.has_valid_layout()
        && mid.sample_rate == side.sample_rate
        && mid.scope == side.scope
        && mid.generation == side.generation
        && mid.presentation_end_samples == side.presentation_end_samples
}

// The existing wire already carries floor_db and step_db. Preserve exact old
// bytes at ordinary levels; use the smallest .01 dB wider step when needed.
// Both Mid/Side arrays use the same step. Whether every client honours it
// must be tested before a product build adopts this proposal.
fn required_step(primary: &[f32], side: &[f32]) -> Option<f32> {
    let mut highest = FLOOR_DB;
    for &v in primary.iter().chain(side) {
        if !v.is_finite() {
            return None;
        }
        highest = highest.max(v);
    }
    // The receiving reader accepts 0.5..=1.0 and keeps the fixed -120 floor.
    // Do not invent a clipped number for a frame outside that contract.
    if highest > FLOOR_DB + 255.0 {
        return None;
    }
    if highest <= FLOOR_DB + 255. * STEP_DB {
        Some(STEP_DB)
    } else {
        Some((((highest - FLOOR_DB) / 255.) * 100.).ceil() / 100.)
    }
}

fn encode_bands(frame: &SpectrumFrame, step: f32) -> String {
    encode_dbfs(&frame.dbfs, step)
}
fn encode_dbfs(levels: &[f32], step: f32) -> String {
    // Validation already rejected non-finite values. Zero marks at/below floor.
    let mut bands = [0u8; SPECTRUM_BAND_COUNT];
    for (out, &db) in bands.iter_mut().zip(levels) {
        if db > FLOOR_DB {
            *out = ((db - FLOOR_DB) / step).round().clamp(1.0, 255.0) as u8;
        }
    }
    base64(&bands)
}

#[cfg(test)]
#[path = "mix_display_spectrum_tests.rs"]
mod tests;
