//! Non-RT two-pass 2×2 transfer readback, with the observed PRE basis.
use super::{StereoStimulusAxis, StereoStimulusBasis, StereoSweepPlan};
use crate::measure_probe_signal::{RESPONSE_SWEEP_RATE_FRACTION, RESPONSE_SWEEP_START_HZ};
use rustfft::{num_complex::Complex64, FftPlanner};
use std::num::NonZeroU64;

pub struct StereoCapturedPass<'a> {
    pub axis: StereoStimulusAxis,
    pub receipt_id: NonZeroU64,
    pub pre: &'a [[f32; 2]],
    pub post: &'a [[f32; 2]],
}

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct StereoTransferCell {
    pub gain_db: f64,
    pub phase_rad: f64,
}

#[derive(Debug, PartialEq)]
pub struct StereoTransferBin {
    pub frequency_hz: f64,
    /// Output row, input column, in the plan's coordinate basis.
    pub matrix: [[Option<StereoTransferCell>; 2]; 2],
}

impl StereoSweepPlan {
    /// The caller proves aligned PRE/POST, an unchanged linear capture route
    /// over both passes, and independent receive floors. Spectrum amplitudes
    /// below fft_bin_floor (normalized complex FFT magnitude) give no
    /// certain cell. The determinant limit is |det X| / ||X||²_F; 0.5 is ideal.
    /// It is a required quality policy, not a substitute for PRE calibration.
    pub fn analyze_captured(
        &self,
        observed: [StereoCapturedPass<'_>; 2],
        fft_bin_floor: f64,
        min_relative_determinant: f64,
    ) -> Option<Vec<StereoTransferBin>> {
        let n = self.source.samples().len();
        if n == 0
            || !fft_bin_floor.is_finite()
            || fft_bin_floor <= 0.0
            || !min_relative_determinant.is_finite()
            || !(0.0..=0.5).contains(&min_relative_determinant)
            || min_relative_determinant == 0.0
            || [observed[0].axis, observed[1].axis] != self.passes()
            || observed[0].receipt_id == observed[1].receipt_id
            || observed.iter().any(|pass| {
                pass.pre.len() != n
                    || pass.post.len() != n
                    || pass
                        .pre
                        .iter()
                        .chain(pass.post)
                        .flatten()
                        .any(|s| !s.is_finite())
            })
        {
            return None;
        }

        let max_bin = n / 2;
        let fft = FftPlanner::new().plan_fft_forward(n);
        let mut workspace = vec![Complex64::default(); n];
        let mut scratch = vec![Complex64::default(); fft.get_inplace_scratch_len()];
        let mut transform = |samples: &[[f32; 2]], axis: usize| {
            for (slot, &[l, r]) in workspace.iter_mut().zip(samples) {
                let (l, r) = (f64::from(l), f64::from(r));
                let sample = match (self.basis, axis) {
                    (StereoStimulusBasis::LeftRight, 0) => l,
                    (StereoStimulusBasis::LeftRight, _) => r,
                    (StereoStimulusBasis::MidSide, 0) => (l + r) * 0.5,
                    (StereoStimulusBasis::MidSide, _) => (l - r) * 0.5,
                };
                *slot = Complex64::new(sample, 0.0);
            }
            fft.process_with_scratch(&mut workspace, &mut scratch);
            workspace[..=max_bin]
                .iter()
                .map(|value| *value / n as f64)
                .collect::<Vec<_>>()
        };
        let [first, second] = observed;
        let x = [
            [transform(first.pre, 0), transform(second.pre, 0)],
            [transform(first.pre, 1), transform(second.pre, 1)],
        ];
        let y = [
            [transform(first.post, 0), transform(second.post, 0)],
            [transform(first.post, 1), transform(second.post, 1)],
        ];
        Some(
            (1..max_bin)
                .map(|k| {
                    let rate = f64::from(self.source.rate_hz());
                    let hz = k as f64 * rate / n as f64;
                    if !(RESPONSE_SWEEP_START_HZ..=rate * RESPONSE_SWEEP_RATE_FRACTION)
                        .contains(&hz)
                    {
                        return StereoTransferBin {
                            frequency_hz: hz,
                            matrix: [[None; 2]; 2],
                        };
                    }
                    let (a, b, c, d) = (x[0][0][k], x[0][1][k], x[1][0][k], x[1][1][k]);
                    let det = a * d - b * c;
                    let norm = a.norm_sqr() + b.norm_sqr() + c.norm_sqr() + d.norm_sqr();
                    if a.norm().hypot(c.norm()) <= fft_bin_floor
                        || b.norm().hypot(d.norm()) <= fft_bin_floor
                        || det.norm() < norm * min_relative_determinant
                        || det.norm() == 0.0
                    {
                        return StereoTransferBin {
                            frequency_hz: hz,
                            matrix: [[None; 2]; 2],
                        };
                    }
                    let inv = [[d / det, -b / det], [-c / det, a / det]];
                    let matrix = std::array::from_fn(|i| {
                        std::array::from_fn(|j| {
                            let h = y[i][0][k] * inv[0][j] + y[i][1][k] * inv[1][j];
                            let floor = fft_bin_floor * (inv[0][j].norm() + inv[1][j].norm());
                            (h.norm() > floor).then(|| StereoTransferCell {
                                gain_db: 20.0 * h.norm().log10(),
                                phase_rad: h.arg(),
                            })
                        })
                    });
                    StereoTransferBin {
                        frequency_hz: hz,
                        matrix,
                    }
                })
                .collect(),
        )
    }
}
