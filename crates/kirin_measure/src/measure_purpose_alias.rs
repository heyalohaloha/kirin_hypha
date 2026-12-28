//! U23/D01: select a coherent high-tone body for later alias comparison.
//! Fold hypotheses and the evidence decision belong to the analyzer.

use crate::measure_probe_signal::{max_body_frames, Probe, ProbeError, ProbePlan, ProbeTable};

#[path = "measure_analysis/aliasing.rs"]
mod analysis;
pub use analysis::{AliasCapture, AliasObservedPaths, AliasProductReadback};

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum FoldStimulusError {
    InvalidRateOrWindow,
    InvalidLevel,
    CarrierOutsideGeneratorBand,
    NoFoldInRequestedOrders,
    NoDistinguishableFold,
    InvalidWaveform(ProbeError),
}

/// The exact bin, sample window and level are shared by the direct control,
/// the non-oversampled path, and the independently oversampled comparison.
#[derive(Debug)]
pub struct FoldStimulusPlan {
    plan: ProbePlan<'static>,
    carrier_bin: u32,
    max_order: u32,
}

impl FoldStimulusPlan {
    pub fn prepare(
        rate_hz: u32,
        frames: u32,
        carrier_bin: u32,
        max_order: u32,
        peak_dbfs: f64,
        peak_ceiling_dbfs: f64,
    ) -> Result<Self, FoldStimulusError> {
        if !(8_000..=384_000).contains(&rate_hz)
            || !(32..=1_048_576).contains(&frames)
            || frames > max_body_frames(rate_hz)
        {
            return Err(FoldStimulusError::InvalidRateOrWindow);
        }
        if !(-120.0..=0.0).contains(&peak_ceiling_dbfs)
            || !(-120.0..=peak_ceiling_dbfs).contains(&peak_dbfs)
        {
            return Err(FoldStimulusError::InvalidLevel);
        }
        if carrier_bin == 0 || 100 * u64::from(carrier_bin) > 45 * u64::from(frames) {
            return Err(FoldStimulusError::CarrierOutsideGeneratorBand);
        }
        // At least one requested harmonic must lie strictly above Nyquist.
        // The analyzer still rejects coincident/ambiguous bins and DC/Nyquist.
        if !(2..=64).contains(&max_order)
            || 2 * u64::from(carrier_bin) * u64::from(max_order) <= u64::from(frames)
        {
            return Err(FoldStimulusError::NoFoldInRequestedOrders);
        }

        let usable = (2..=max_order)
            .any(|order| distinguishable_fold_bin(carrier_bin, frames, max_order, order).is_some());
        if !usable {
            return Err(FoldStimulusError::NoDistinguishableFold);
        }

        Ok(Self {
            plan: ProbePlan {
                rate_hz,
                seed: 0,
                sync_peak_dbfs: None,
                probe: Probe::Sine {
                    hz: f64::from(carrier_bin) * f64::from(rate_hz) / f64::from(frames),
                    frames,
                    peak_dbfs,
                },
            },
            carrier_bin,
            max_order,
        })
    }

    pub fn plan(&self) -> ProbePlan<'static> {
        self.plan
    }

    pub fn analysis_selection(&self) -> (u32, u32) {
        (self.carrier_bin, self.max_order)
    }

    /// This only allocates a table off the real-time thread and grants no
    /// permission to emit it. Keep the control's carrier and window unchanged.
    pub fn render_offline(&self) -> Result<ProbeTable, FoldStimulusError> {
        self.plan
            .build_offline()
            .map_err(FoldStimulusError::InvalidWaveform)
    }
}

// Own the same integer-bin selection at preparation and at readback.
fn distinguishable_fold_bin(
    carrier_bin: u32,
    frames: u32,
    max_order: u32,
    order: u32,
) -> Option<u32> {
    let window = u64::from(frames);
    let carrier = u64::from(carrier_bin);
    let folded_bin = |order: u32| {
        let raw = (carrier * u64::from(order)) % window;
        raw.min(window - raw)
    };
    let bin = folded_bin(order);
    (2 * carrier * u64::from(order) > window
        && bin != 0
        && 2 * bin < window
        && bin != carrier
        && (2..=max_order).all(|other| other == order || folded_bin(other) != bin))
    .then_some(bin as u32)
}
