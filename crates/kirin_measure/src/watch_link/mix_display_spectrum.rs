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
        Some(Self {
            scope,
            mode,
            min_hz: layout.min_hz,
            max_hz: layout.max_hz,
            band_count: SPECTRUM_BAND_COUNT,
            step_db: STEP_DB,
            floor_db: FLOOR_DB,
            bands: encode_dbfs(primary),
            bands_side: (!side.is_empty()).then(|| encode_dbfs(side)),
            approximate_below_hz: layout.approximate_below_hz,
        })
    }

    pub(super) fn from_frames(frames: &WatchSpectrumFrames) -> Option<Self> {
        let primary = &frames.primary;
        if !primary.has_valid_layout() {
            return None;
        }
        let bands_side = if let Some(side) = &frames.side {
            if !same_aperture(primary, side) {
                return None;
            }
            Some(encode_bands(side))
        } else {
            None
        };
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
            step_db: STEP_DB,
            floor_db: FLOOR_DB,
            bands: encode_bands(primary),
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

fn encode_bands(frame: &SpectrumFrame) -> String {
    encode_dbfs(&frame.dbfs)
}

fn encode_dbfs(levels: &[f32]) -> String {
    // Validation already rejected non-finite values. Zero marks at/below floor.
    let mut bands = [0u8; SPECTRUM_BAND_COUNT];
    for (out, &db) in bands.iter_mut().zip(levels) {
        if db > FLOOR_DB {
            *out = ((db - FLOOR_DB) / STEP_DB).round().clamp(1.0, 255.0) as u8;
        }
    }
    base64(&bands)
}

#[cfg(test)]
#[path = "mix_display_spectrum_tests.rs"]
mod tests;
