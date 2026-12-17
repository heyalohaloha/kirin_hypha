//! Non-RT two-tone readback. No stimulus emission, capture, or standards certification.
use super::{ImdReference, PreparedImdRecipe};
use rustfft::{num_complex::Complex64, FftPlanner};
use std::num::NonZeroU64;

pub struct ImdCapturedChannel<'a> {
    pub receipt_id: NonZeroU64,
    pub samples: &'a [f32],
}

pub struct ImdObservedControls<'a> {
    pub both: ImdCapturedChannel<'a>,
    pub lower_only: ImdCapturedChannel<'a>,
    pub upper_only: ImdCapturedChannel<'a>,
    pub bypass_both: ImdCapturedChannel<'a>,
}

#[derive(Debug, PartialEq)]
pub struct ImdProductReadback {
    pub frequency_hz: u32,
    /// Omitted below the verified floor or when a control contains the component.
    pub dbc: Option<f64>,
}

#[derive(Debug, PartialEq)]
pub struct ImdReadback {
    pub products: Vec<ImdProductReadback>,
    pub second_order_dbc: Option<f64>,
    pub third_order_dbc: Option<f64>,
    pub combined_dbc: Option<f64>,
}

impl PreparedImdRecipe {
    /// One aligned channel at a time. The owner proves that all four receipts
    /// share this prepared rate, aperture and capture route (except for bypass),
    /// and provides an independently qualified absolute amplitude floor.
    /// Controls never get subtracted from the mixed phases; an ambiguous
    /// component and totals depending on it remain unavailable.
    pub fn analyze_captured(
        &self,
        observed: ImdObservedControls<'_>,
        detection_floor_amplitude: f64,
    ) -> Option<ImdReadback> {
        let count = self.frames as usize;
        if !detection_floor_amplitude.is_finite() || detection_floor_amplitude <= 0.0 {
            return None;
        }
        let runs = [
            observed.both,
            observed.lower_only,
            observed.upper_only,
            observed.bypass_both,
        ];
        for (i, run) in runs.iter().enumerate() {
            if run.samples.len() != count
                || run.samples.iter().any(|sample| !sample.is_finite())
                || runs[..i]
                    .iter()
                    .any(|earlier| earlier.receipt_id == run.receipt_id)
            {
                return None;
            }
        }

        let (carriers, bins) = self.analysis_bins();
        let bins: Vec<_> = bins.collect();
        let fft = FftPlanner::new().plan_fft_forward(count);
        let mut spectrum = vec![Complex64::default(); count];
        let mut scratch = vec![Complex64::default(); fft.get_inplace_scratch_len()];
        let mut spectra = runs.iter().map(|run| {
            for (slot, &sample) in spectrum.iter_mut().zip(run.samples) {
                *slot = Complex64::new(f64::from(sample), 0.0);
            }
            // All requested bins are integer-cycle and strictly below Nyquist.
            fft.process_with_scratch(&mut spectrum, &mut scratch);
            let level = |bin: usize| 2.0 * spectrum[bin].norm() / count as f64;
            (
                carriers.map(level),
                bins.iter().copied().map(level).collect::<Vec<_>>(),
            )
        });
        let ([low, high], mixed) = spectra.next()?;
        if low <= detection_floor_amplitude || high <= detection_floor_amplitude {
            return None;
        }
        let reference = match self.reference {
            ImdReference::UpperCarrier => high,
            ImdReference::CarrierAmplitudeSum => low + high,
        };
        let ([lower_control, unintended_upper], lower_bins) = spectra.next()?;
        let ([unintended_lower, upper_control], upper_bins) = spectra.next()?;
        let ([bypass_lower, bypass_upper], bypass_bins) = spectra.next()?;
        // An empty or mislabelled control is not evidence that the
        // stimulus arrived without an IMD product.
        if [lower_control, upper_control, bypass_lower, bypass_upper]
            .into_iter()
            .any(|carrier| carrier <= detection_floor_amplitude)
            || unintended_upper > detection_floor_amplitude
            || unintended_lower > detection_floor_amplitude
        {
            return None;
        }
        let controls = [lower_bins, upper_bins, bypass_bins];
        let levels: Vec<_> = mixed
            .into_iter()
            .enumerate()
            .map(|(i, level)| {
                (level > detection_floor_amplitude
                    && controls
                        .iter()
                        .all(|control| control[i] <= detection_floor_amplitude))
                .then_some(level)
            })
            .collect();
        let dbc = |level: f64| 20.0 * (level.log10() - reference.log10());
        let total = |indices: &[usize]| {
            indices
                .iter()
                .try_fold(0.0, |sum, &i| Some(sum + levels[i]?))
                .map(dbc)
        };
        let (second, third): (&[usize], &[usize]) = match self.reference {
            ImdReference::UpperCarrier => (&[1, 2], &[0, 3]),
            ImdReference::CarrierAmplitudeSum => (&[0], &[1, 2]),
        };
        let all: Vec<_> = (0..levels.len()).collect();
        Some(ImdReadback {
            products: self
                .product_hz
                .iter()
                .zip(&levels)
                .map(|(&frequency_hz, &level)| ImdProductReadback {
                    frequency_hz,
                    dbc: level.map(dbc),
                })
                .collect(),
            second_order_dbc: total(second),
            third_order_dbc: total(third),
            combined_dbc: total(&all),
        })
    }
}
