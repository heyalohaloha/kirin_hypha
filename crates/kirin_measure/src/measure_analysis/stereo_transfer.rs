//! Non-RT two-pass 2×2 transfer readback, with the observed PRE basis.
use super::{StereoStimulusAxis, StereoStimulusBasis, StereoSweepPlan};
use crate::measure_probe_response::log_sweep::QuietLines;
use crate::measure_probe_signal::{RESPONSE_SWEEP_RATE_FRACTION, RESPONSE_SWEEP_START_HZ};
use rustfft::{num_complex::Complex64, FftPlanner};
use std::num::NonZeroU64;
#[path = "stereo_resolution.rs"]
mod resolution;

pub struct StereoCapturedPass<'a> {
    pub axis: StereoStimulusAxis,
    pub receipt_id: NonZeroU64,
    pub pre: &'a [[f32; 2]],
    pub post: &'a [[f32; 2]],
}

/// One grid frequency with its transfer cells, two PRE channels by three POST takes.
pub type StereoTransferRow = (f64, [[Option<StereoTransferCell>; 3]; 2]);

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct StereoTransferCell {
    pub gain_db: f64,
    pub phase_rad: f64,
    pub gain_resolved: bool,
    pub phase_resolved: bool,
    pub tail_cut: bool,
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
            if crate::measure_cancel::cancelled() {
                return None;
            }
            fft.process_with_scratch(&mut workspace, &mut scratch);
            Some(
                workspace[..=max_bin]
                    .iter()
                    .map(|value| *value / n as f64)
                    .collect::<Vec<_>>(),
            )
        };
        let [first, second] = observed;
        let x = [
            [transform(first.pre, 0)?, transform(second.pre, 0)?],
            [transform(first.pre, 1)?, transform(second.pre, 1)?],
        ];
        let y = [
            [transform(first.post, 0)?, transform(second.post, 0)?],
            [transform(first.post, 1)?, transform(second.post, 1)?],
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
                                gain_resolved: true,
                                phase_resolved: true,
                                tail_cut: false,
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

// Read exactly one verified column; never infer its independent partner.
// This entrypoint is limited to orthogonal program axes. For arbitrary PRE,
// a 2 x 2 inverse and a determinant check are required (analyze_captured).
impl StereoSweepPlan {
    pub fn one_axis(
        &self,
        axis: StereoStimulusAxis,
        pre: &[[f32; 2]],
        // Each take's output and what it held once the sweep had died away
        // (empty when the capture has none), both interleaved.
        takes: [(&[f32], &[f32]); 3],
        lags: [f64; 3],
        floor: crate::measure_probe_response::SweepNoiseFloor,
        grid: &[f64],
    ) -> Option<Vec<StereoTransferRow>> {
        let n = self.source.samples().len();
        let fs = f64::from(self.source.rate_hz());
        let post = takes.map(|(post, _)| post);
        if takes
            .iter()
            .any(|(_, q)| q.len() % 2 != 0 || q.iter().any(|x| !x.is_finite()))
        {
            return None;
        }
        if n == 0
            || !floor.is_usable()
            || lags.iter().any(|lag| !(0.0..=2.0 * fs).contains(lag))
            || pre != &*self.render_pass_offline(axis).ok()?
            || post
                .iter()
                .any(|p| p.len() != n * 2 || p.iter().any(|x| !x.is_finite()))
        {
            return None;
        }
        let which = self.passes().iter().position(|x| *x == axis)?;
        let indexes = grid
            .iter()
            .map(|&hz| {
                let k = (hz * n as f64 / fs).round();
                (hz.is_finite() && hz > 0. && k > 0.).then_some(k as usize)
            })
            .collect::<Option<Vec<_>>>()?;
        let fft = FftPlanner::new().plan_fft_forward(n);
        let mut work = vec![Complex64::default(); n];
        let mut scratch = vec![Complex64::default(); fft.get_inplace_scratch_len()];
        let input = |l: f32, r: f32, j| {
            let (l, r) = (f64::from(l), f64::from(r));
            match (self.basis, j) {
                (StereoStimulusBasis::LeftRight, 0) => l,
                (StereoStimulusBasis::LeftRight, _) => r,
                (StereoStimulusBasis::MidSide, 0) => (l + r) * 0.5,
                (StereoStimulusBasis::MidSide, _) => (l - r) * 0.5,
            }
        };
        let mut transform = |samples: Option<&[f32]>, lane: usize| {
            for (i, s) in work.iter_mut().enumerate() {
                let [l, r] = samples.map_or(pre[i], |p| [p[2 * i], p[2 * i + 1]]);
                *s = Complex64::new(input(l, r, lane), 0.);
            }
            if crate::measure_cancel::cancelled() {
                return None;
            }
            fft.process_with_scratch(&mut work, &mut scratch);
            Some(work.iter().map(|v| *v / n as f64).collect::<Vec<_>>())
        };
        let x = transform(None, which)?;
        let y = [
            [
                transform(Some(post[0]), 0)?,
                transform(Some(post[1]), 0)?,
                transform(Some(post[2]), 0)?,
            ],
            [
                transform(Some(post[0]), 1)?,
                transform(Some(post[1]), 1)?,
                transform(Some(post[2]), 1)?,
            ],
        ];
        let quality: [[Vec<resolution::Witness>; 3]; 2] = std::array::from_fn(|j| {
            std::array::from_fn(|t| resolution::check(&x, &y[j][t], &indexes, fs, floor.source))
        });
        if crate::measure_cancel::cancelled() {
            return None;
        }
        // Hum is at single frequencies, far above what the broadband floor
        // says there: each output lane's own quiet lines limit its readings.
        let lines: [[Option<QuietLines>; 3]; 2] = std::array::from_fn(|lane| {
            takes.map(|(_, quiet)| {
                let mixed: Vec<f32> = quiet
                    .as_chunks::<2>()
                    .0
                    .iter()
                    .map(|f| input(f[0], f[1], lane) as f32)
                    .collect();
                QuietLines::read(&mixed, fs)
            })
        });
        // Without a quiet output the whole quiet RMS may be one line anywhere.
        let anywhere = floor.capture * (n as f64 / 2.).sqrt();
        if crate::measure_cancel::cancelled() {
            return None;
        }
        Some(
            indexes
                .iter()
                .enumerate()
                .map(|(i, &k)| {
                    let hz = k as f64 * fs / n as f64;
                    let coeff = |j: usize, t: usize| -> Option<StereoTransferCell> {
                        if hz < RESPONSE_SWEEP_START_HZ || hz >= fs * RESPONSE_SWEEP_RATE_FRACTION {
                            return None;
                        }
                        let pre = *x.get(k)?;
                        let post = *y[j][t].get(k)?;
                        let fixed = lines[j][t].as_ref().map_or(anywhere, |l| l.at(hz, n));
                        if pre.norm() <= 10. * floor.source
                            || post.norm() <= 10. * floor.capture.max(fixed)
                        {
                            return None;
                        }
                        let h = post / pre
                            * Complex64::from_polar(
                                1.,
                                std::f64::consts::TAU
                                    * crate::measure_probe_delay::split_lag(lags[t]).1
                                    * hz
                                    / fs,
                            );
                        let gain_db = 20. * h.norm().log10();
                        let phase_rad = h.arg();
                        (gain_db.is_finite() && phase_rad.is_finite()).then_some(
                            StereoTransferCell {
                                gain_db,
                                phase_rad,
                                gain_resolved: quality[j][t][i].gain,
                                phase_resolved: quality[j][t][i].phase,
                                tail_cut: quality[j][t][i].tail_cut,
                            },
                        )
                    };
                    (
                        hz,
                        std::array::from_fn(|j| std::array::from_fn(|t| coeff(j, t))),
                    )
                })
                .collect(),
        )
    }
}

#[cfg(test)]
#[path = "stereo_transfer_hum_tests.rs"]
mod hum_tests;
