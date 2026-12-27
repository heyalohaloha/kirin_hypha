//! U22/D01: analytically coherent two-tone recipe, with separate controls.
//! No playback authority, host route, recording, or claim of standards compliance.

#[path = "measure_analysis/intermodulation.rs"]
mod analysis;
pub use analysis::{ImdCapturedChannel, ImdObservedControls, ImdProductReadback, ImdReadback};

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum ImdDesignRecipe {
    LowHighSidebands,
    ClosePairDifference,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum ImdReference {
    UpperCarrier,
    CarrierAmplitudeSum,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum ImdStimulus {
    BothCarriers,
    LowerOnly,
    UpperOnly,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum ImdPlanError {
    InvalidSampleRate,
    InvalidWindow,
    InvalidPeakCeiling,
    NonCoherentOrOutsideBand,
    CoincidentComponent,
}

#[derive(Debug)]
pub struct PreparedImdRecipe {
    rate_hz: u32,
    frames: u32,
    peak_ceiling_dbfs: f64,
    carrier_hz: [u32; 2],
    relative_amplitude: [f64; 2],
    product_hz: &'static [u32],
    reference: ImdReference,
}

impl ImdDesignRecipe {
    /// Frequencies and component definitions follow the current design paper.
    /// A dBFS sample-peak upper bound is required and is not sound-level safety.
    pub fn prepare(
        self,
        rate_hz: u32,
        frames: u32,
        peak_ceiling_dbfs: f64,
    ) -> Result<PreparedImdRecipe, ImdPlanError> {
        if !(8_000..=384_000).contains(&rate_hz) {
            return Err(ImdPlanError::InvalidSampleRate);
        }
        if !(32..=1_048_576).contains(&frames) {
            return Err(ImdPlanError::InvalidWindow);
        }
        if !(-120.0..=0.0).contains(&peak_ceiling_dbfs) {
            return Err(ImdPlanError::InvalidPeakCeiling);
        }
        let (carrier_hz, relative_amplitude, product_hz, reference) = match self {
            Self::LowHighSidebands => (
                [60, 7000],
                [0.8, 0.2],
                &[6880, 6940, 7060, 7120][..],
                ImdReference::UpperCarrier,
            ),
            Self::ClosePairDifference => (
                [19000, 20000],
                [0.5, 0.5],
                &[1000, 18000, 21000][..],
                ImdReference::CarrierAmplitudeSum,
            ),
        };
        let mut seen = [0_u64; 6];
        for (n, hz) in carrier_hz.iter().chain(product_hz).enumerate() {
            let cycles = u64::from(*hz) * u64::from(frames);
            if !crate::engine::metric_rate_supported(
                rate_hz,
                crate::engine::RateMetric::Carrier(*hz),
            ) || cycles % u64::from(rate_hz) != 0
            {
                return Err(ImdPlanError::NonCoherentOrOutsideBand);
            }
            let bin = cycles / u64::from(rate_hz);
            if seen[..n].contains(&bin) {
                return Err(ImdPlanError::CoincidentComponent);
            }
            seen[n] = bin;
        }
        Ok(PreparedImdRecipe {
            rate_hz,
            frames,
            peak_ceiling_dbfs,
            carrier_hz,
            relative_amplitude,
            product_hz,
            reference,
        })
    }
}

impl PreparedImdRecipe {
    pub fn reference(&self) -> ImdReference {
        self.reference
    }

    pub fn analysis_bins(&self) -> ([usize; 2], impl Iterator<Item = usize> + '_) {
        let frames = u64::from(self.frames);
        let rate_hz = u64::from(self.rate_hz);
        let bin = move |hz| (u64::from(hz) * frames / rate_hz) as usize;
        (
            self.carrier_hz.map(bin),
            self.product_hz.iter().copied().map(bin),
        )
    }

    /// Allocate a body-only offline table. Controls have the same individual
    /// carrier level, phases and window as the mixed stimulus; never normalize
    /// them separately. Capture a no-op path with BothCarriers for the floor.
    pub fn render_offline(&self, stimulus: ImdStimulus) -> Box<[f64]> {
        let ceiling = 10.0_f64.powf(self.peak_ceiling_dbfs / 20.0);
        let [lo, hi] = self
            .carrier_hz
            .map(|hz| std::f64::consts::TAU * f64::from(hz) / f64::from(self.rate_hz));
        let [a, b] = self.relative_amplitude;
        (0..self.frames)
            .map(|n| {
                let n = f64::from(n);
                let low = if stimulus == ImdStimulus::UpperOnly {
                    0.0
                } else {
                    a * (lo * n).sin()
                };
                let high = if stimulus == ImdStimulus::LowerOnly {
                    0.0
                } else {
                    b * (hi * n).sin()
                };
                ceiling * (low + high)
            })
            .collect()
    }
}
