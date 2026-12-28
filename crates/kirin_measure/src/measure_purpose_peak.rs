//! U27/D01 offline signal for separating sample peak from reconstructed peak.
//! The ideal analytic reference is not a measurement or meter certification.

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum PeakLane {
    Left,
    Right,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum PeakPlanError {
    InvalidRateOrWindow,
    InvalidLevel,
}

pub struct QuarterRatePeakPlan {
    rate_hz: u32,
    frames: u32,
    ideal_peak_dbfs: f64,
}

impl QuarterRatePeakPlan {
    /// Match the existing level analyzer's aperture envelope while requiring
    /// full cycles. Bound the ideal between-sample peak, not the lower samples.
    pub fn prepare(
        rate_hz: u32,
        apertures: u32,
        ideal_peak_dbfs: f64,
        ideal_peak_ceiling_dbfs: f64,
    ) -> Result<Self, PeakPlanError> {
        if !(8_000..=384_000).contains(&rate_hz) || !(4..=100).contains(&apertures) {
            return Err(PeakPlanError::InvalidRateOrWindow);
        }
        let frames = ((rate_hz + 5) / 10) * apertures;
        if !frames.is_multiple_of(4) {
            return Err(PeakPlanError::InvalidRateOrWindow);
        }
        if !(-120.0..=0.0).contains(&ideal_peak_ceiling_dbfs)
            || !(-120.0..=ideal_peak_ceiling_dbfs).contains(&ideal_peak_dbfs)
        {
            return Err(PeakPlanError::InvalidLevel);
        }
        Ok(Self {
            rate_hz,
            frames,
            ideal_peak_dbfs,
        })
    }

    pub fn carrier_hz(&self) -> f64 {
        f64::from(self.rate_hz) / 4.0
    }

    /// (sample-peak dBFS, ideal continuous sinusoid peak dB relative to FS).
    /// A finite capture or a particular interpolator can behave differently.
    pub fn analytic_peaks_db(&self) -> (f64, f64) {
        (
            self.ideal_peak_dbfs - 10.0 * 2.0_f64.log10(),
            self.ideal_peak_dbfs,
        )
    }

    fn phases(&self) -> [f32; 4] {
        let amplitude =
            (10.0_f64.powf(self.ideal_peak_dbfs / 20.0) / std::f64::consts::SQRT_2) as f32;
        [amplitude, -amplitude, -amplitude, amplitude]
    }

    /// The same quarter-rate stimulus for a genuinely mono capture.
    pub fn render_mono_offline(&self) -> Box<[f32]> {
        let phases = self.phases();
        (0..self.frames).map(|i| phases[(i % 4) as usize]).collect()
    }

    /// Explicit single-lane two-channel tables; the quiet lane is not proof
    /// of measured silence or isolation. This does not start an audio device.
    pub fn render_offline(&self, lane: PeakLane) -> Box<[[f32; 2]]> {
        let phases = self.phases();
        (0..self.frames)
            .map(|i| match lane {
                PeakLane::Left => [phases[(i % 4) as usize], 0.0],
                PeakLane::Right => [0.0, phases[(i % 4) as usize]],
            })
            .collect()
    }
}
