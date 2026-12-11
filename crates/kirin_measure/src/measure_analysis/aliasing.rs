//! Non-RT alias readback for the existing coherent carrier plan.
use super::{distinguishable_fold_bin, FoldStimulusPlan, Probe};
use crate::measure_harmonics::DistortionDbc;
use rustfft::{num_complex::Complex64, FftPlanner};
use std::num::NonZeroU64;

pub struct AliasCapture<'a> {
    pub receipt_id: NonZeroU64,
    pub samples: &'a [f32],
}

pub struct AliasObservedPaths<'a> {
    pub direct_control: AliasCapture<'a>,
    pub without_oversampling: AliasCapture<'a>,
    pub with_oversampling: AliasCapture<'a>,
}

#[derive(Debug, PartialEq)]
pub struct AliasProductReadback {
    pub order: u32,
    pub folded_hz: f64,
    pub without_oversampling: Option<DistortionDbc>,
    pub with_oversampling: Option<DistortionDbc>,
    /// An upper bound is not substituted into the reduction.
    pub reduction_db: Option<f64>,
}

impl FoldStimulusPlan {
    /// The owner proves the same rate, route epoch, integer-cycle aperture,
    /// independently selected treatment, and one channel across the three
    /// captures. This only reads already captured observations. A target
    /// already present in the direct control cannot be attributed to aliasing.
    pub fn analyze_captured(
        &self,
        observed: AliasObservedPaths<'_>,
        independent_bin_floor_rms: f64,
    ) -> Option<Vec<AliasProductReadback>> {
        let Probe::Sine { frames, .. } = self.plan.probe else {
            return None;
        };
        let n = frames as usize;
        let floor = independent_bin_floor_rms.powi(2);
        if independent_bin_floor_rms <= 0.0 || !floor.is_finite() || floor == 0.0 {
            return None;
        }
        let runs = [
            observed.direct_control,
            observed.without_oversampling,
            observed.with_oversampling,
        ];
        for (i, run) in runs.iter().enumerate() {
            if run.samples.len() != n
                || run.samples.iter().any(|value| !value.is_finite())
                || runs[..i]
                    .iter()
                    .any(|prior| prior.receipt_id == run.receipt_id)
            {
                return None;
            }
        }
        let bins: Vec<_> = (2..=self.max_order)
            .filter_map(|order| {
                distinguishable_fold_bin(self.carrier_bin, frames, self.max_order, order)
                    .map(|bin| (order, bin))
            })
            .collect();
        if bins.is_empty() {
            return None;
        }
        let fft = FftPlanner::new().plan_fft_forward(n);
        let mut spectrum = vec![Complex64::default(); n];
        let mut scratch = vec![Complex64::default(); fft.get_inplace_scratch_len()];
        let mut data = runs.iter().map(|run| {
            for (slot, &sample) in spectrum.iter_mut().zip(run.samples) {
                *slot = Complex64::new(f64::from(sample), 0.0);
            }
            fft.process_with_scratch(&mut spectrum, &mut scratch);
            let power = |bin: u32| 2.0 * spectrum[bin as usize].norm_sqr() / (n as f64).powi(2);
            (
                power(self.carrier_bin),
                bins.iter().map(|&(_, bin)| power(bin)).collect::<Vec<_>>(),
            )
        });
        let (control_carrier, control) = data.next()?;
        let (without_carrier, without) = data.next()?;
        let (with_carrier, with) = data.next()?;
        drop(data);
        if [control_carrier, without_carrier, with_carrier]
            .into_iter()
            .any(|carrier| carrier <= floor)
        {
            return None;
        }
        let value = |control_power, power: f64, carrier: f64| {
            if control_power > floor {
                return None;
            }
            let dbc = |p: f64| 10.0 * (p.log10() - carrier.log10());
            Some(if power <= floor {
                DistortionDbc::AtMost(dbc(floor))
            } else {
                DistortionDbc::Observed(dbc(power))
            })
        };
        Some(
            bins.into_iter()
                .enumerate()
                .map(|(i, (order, bin))| {
                    let a = value(control[i], without[i], without_carrier);
                    let b = value(control[i], with[i], with_carrier);
                    let reduction_db = match (a, b) {
                        (Some(DistortionDbc::Observed(a)), Some(DistortionDbc::Observed(b))) => {
                            Some(a - b)
                        }
                        _ => None,
                    };
                    AliasProductReadback {
                        order,
                        folded_hz: f64::from(bin) * f64::from(self.plan.rate_hz)
                            / f64::from(frames),
                        without_oversampling: a,
                        with_oversampling: b,
                        reduction_db,
                    }
                })
                .collect(),
        )
    }
}
