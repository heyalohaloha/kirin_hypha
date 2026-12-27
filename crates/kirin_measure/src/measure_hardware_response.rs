//! U30 raw spectral baseline correction. No use of calibrated output as a
//! routing decision, front-panel action, or DAW delay correction.
use super::{same_stimulus_level, valid_dbfs, HardwareContext};
use crate::measure_probe_response::{ambiguous_phase_edge, ResponseBin};
use std::f64::consts::{PI, TAU};

#[derive(Clone, Copy, Debug)]
pub struct RawSweepCapture<'a> {
    pub context: HardwareContext,
    /// Identifies the same sweep signal/level and integration conditions.
    pub sweep_id: u64,
    pub capture_epoch: u64,
    pub stimulus_rms_dbfs: f64,
    /// Unaltered raw basis, before app-level alignment or gain matching.
    pub bins: &'a [ResponseBin],
}

#[derive(Clone, Copy, Debug)]
pub struct HardwareResponseBaseline<'a> {
    pub calibration_id: u64,
    pub capture: RawSweepCapture<'a>,
}

#[derive(Clone, Debug, PartialEq)]
pub struct CorrectedHardwareResponse {
    pub calibration_id: u64,
    pub bins: Vec<ResponseBin>,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum HardwareResponseError {
    InvalidCapture,
    Uncalibrated,
    ReusedCapture,
}

fn valid_capture(capture: RawSweepCapture<'_>) -> bool {
    let ctx = capture.context;
    let finite = |n: Option<f64>| n.is_none_or(f64::is_finite);
    (8_000..=384_000).contains(&ctx.sample_rate_hz)
        && ctx.input_path_id != 0
        && ctx.output_path_id != 0
        && ctx.configuration_epoch != 0
        && capture.sweep_id != 0
        && capture.capture_epoch != 0
        && valid_dbfs(capture.stimulus_rms_dbfs)
        && !capture.bins.is_empty()
        && capture.bins.iter().all(|bin| {
            bin.hz.is_finite()
                && (0.0..=f64::from(ctx.sample_rate_hz) / 2.0).contains(&bin.hz)
                && finite(bin.gain_db)
                && finite(bin.phase_radians)
                && finite(bin.group_delay_seconds)
        })
        && capture.bins.windows(2).all(|bins| bins[0].hz < bins[1].hz)
}

fn difference(observed: Option<f64>, baseline: Option<f64>) -> Option<f64> {
    let difference = observed? - baseline?;
    difference.is_finite().then_some(difference)
}

pub fn subtract_interface_response(
    observed: RawSweepCapture<'_>,
    baseline: Option<HardwareResponseBaseline<'_>>,
) -> Result<CorrectedHardwareResponse, HardwareResponseError> {
    if !valid_capture(observed) {
        return Err(HardwareResponseError::InvalidCapture);
    }
    let baseline = baseline
        .filter(|b| b.calibration_id != 0 && valid_capture(b.capture))
        .ok_or(HardwareResponseError::Uncalibrated)?;
    let control = baseline.capture;
    if observed.context != control.context
        || observed.sweep_id != control.sweep_id
        || !same_stimulus_level(observed.stimulus_rms_dbfs, control.stimulus_rms_dbfs)
        || observed.bins.len() != control.bins.len()
        || observed
            .bins
            .iter()
            .zip(control.bins)
            .any(|(a, b)| a.hz != b.hz)
    {
        return Err(HardwareResponseError::Uncalibrated);
    }
    if observed.capture_epoch == control.capture_epoch {
        return Err(HardwareResponseError::ReusedCapture);
    }

    let mut previous_phase: Option<f64> = None;
    let mut bins: Vec<_> = observed
        .bins
        .iter()
        .zip(control.bins)
        .map(|(actual, original)| {
            let gain_db = difference(actual.gain_db, original.gain_db);
            let raw_phase =
                gain_db.and_then(|_| difference(actual.phase_radians, original.phase_radians));
            let phase_radians = raw_phase.and_then(|raw| {
                let phase = if let Some(previous) = previous_phase {
                    let delta = ((raw - previous + PI).rem_euclid(TAU)) - PI;
                    let corrected = previous + delta;
                    // Either direction fits the same half turn. Do not
                    // let that choice become a proven phase or group delay.
                    if ambiguous_phase_edge(previous, corrected) {
                        return None;
                    }
                    corrected
                } else {
                    ((raw + PI).rem_euclid(TAU)) - PI
                };
                phase.is_finite().then_some(phase)
            });
            previous_phase = phase_radians;
            ResponseBin {
                hz: actual.hz,
                gain_db,
                phase_radians,
                group_delay_seconds: phase_radians.and_then(|_| {
                    difference(actual.group_delay_seconds, original.group_delay_seconds)
                }),
            }
        })
        .collect();

    // Two individually valid spectra can still have disjoint support. A
    // calibration ID alone must never turn an all-missing sweep into a pass.
    if !bins.iter().any(|bin| bin.gain_db.is_some()) {
        return Err(HardwareResponseError::Uncalibrated);
    }

    // A computed raw group-delay number is not enough if correcting against
    // the common reference removes either neighbor needed by its derivative.
    // Keep the original phase samples, but do not draw delay through edges
    // or gaps, even if a caller supplied precomputed delay for those bins.
    for i in 0..bins.len() {
        let supported = i > 0
            && i + 1 < bins.len()
            && bins[i - 1..=i + 1]
                .iter()
                .all(|bin| bin.phase_radians.is_some());
        if !supported {
            bins[i].group_delay_seconds = None;
        }
    }

    Ok(CorrectedHardwareResponse {
        calibration_id: baseline.calibration_id,
        bins,
    })
}

/// A raw, finite POST plateau at the full-scale boundary is only a warning.
/// No inference about the physical clipping stage; no numerical value is erased.
pub fn post_input_clip_warning(post: &[f32]) -> bool {
    post_input_clip_warning_interleaved(post, 1)
}

/// Runs separately in each actual returned channel. Never counts adjacent
/// L/R samples as successive time samples.
pub fn post_input_clip_warning_interleaved(post: &[f32], channels: usize) -> bool {
    if !matches!(channels, 1 | 2)
        || !post.len().is_multiple_of(channels)
        || post.iter().any(|x| !x.is_finite())
    {
        return false;
    }
    let threshold = 10.0_f64.powf(-0.01 / 20.0);
    (0..channels).any(|channel| {
        let lane = || post.iter().skip(channel).step_by(channels).copied();
        let peak = lane().map(f32::abs).fold(0.0_f32, f32::max);
        if f64::from(peak) < threshold {
            return false;
        }
        let (mut previous, mut run) = (0.0, 0);
        for value in lane() {
            run = if value.abs() != peak {
                0
            } else if value == previous {
                run + 1
            } else {
                1
            };
            if run >= 3 {
                return true;
            }
            previous = value;
        }
        false
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    fn fixture(bins: &[ResponseBin], capture_epoch: u64) -> RawSweepCapture<'_> {
        RawSweepCapture {
            context: HardwareContext {
                sample_rate_hz: 48_000,
                input_path_id: 1,
                output_path_id: 2,
                configuration_epoch: 3,
            },
            sweep_id: 5,
            capture_epoch,
            stimulus_rms_dbfs: -18.0,
            bins,
        }
    }

    fn bin(hz: f64, gain: Option<f64>, phase: Option<f64>, delay: Option<f64>) -> ResponseBin {
        ResponseBin {
            hz,
            gain_db: gain,
            phase_radians: phase,
            group_delay_seconds: delay,
        }
    }

    #[test]
    fn takes_out_the_same_interface_response_without_inventing_unobserved_bins() {
        let original = [
            bin(100.0, Some(-3.0), Some(-0.1), Some(0.0001)),
            bin(200.0, Some(-4.0), Some(0.0), Some(0.0001)),
            bin(300.0, Some(-4.0), Some(0.1), Some(0.0001)),
            bin(400.0, None, None, None),
            bin(500.0, Some(-4.0), Some(0.3), Some(0.0001)),
        ];
        let actual = [
            bin(100.0, Some(-1.0), Some(0.2), Some(0.0003)),
            bin(200.0, Some(-2.0), Some(0.3), Some(0.0003)),
            bin(300.0, Some(-2.0), Some(0.4), Some(0.0003)),
            bin(400.0, Some(-2.0), Some(0.2), Some(0.0003)),
            bin(500.0, Some(-3.0), Some(TAU + 0.8), Some(0.0001)),
        ];
        let baseline = HardwareResponseBaseline {
            calibration_id: 11,
            capture: fixture(&original, 7),
        };
        let comparison = subtract_interface_response(fixture(&actual, 8), Some(baseline)).unwrap();
        assert_eq!(comparison.calibration_id, 11);
        assert!((comparison.bins[0].gain_db.unwrap() - 2.0).abs() < 0.02);
        assert!((comparison.bins[0].phase_radians.unwrap() - 0.3).abs() < 1e-10);
        assert!((comparison.bins[1].group_delay_seconds.unwrap() - 0.0002).abs() < 1e-10);
        assert_eq!(comparison.bins[3], bin(400.0, None, None, None));
        assert!((comparison.bins[4].phase_radians.unwrap() - 0.5).abs() < 1e-10);
        for i in [0, 2, 3, 4] {
            assert_eq!(comparison.bins[i].group_delay_seconds, None);
        }
    }

    #[test]
    fn changed_sweep_context_grid_or_reused_capture_is_not_calibrated() {
        let bins = [bin(100.0, Some(-3.0), Some(-0.1), None)];
        let baseline = HardwareResponseBaseline {
            calibration_id: 11,
            capture: fixture(&bins, 7),
        };
        let observed = fixture(&bins, 8);
        assert_eq!(
            subtract_interface_response(observed, None),
            Err(HardwareResponseError::Uncalibrated)
        );
        for mismatch in [
            RawSweepCapture {
                sweep_id: 6,
                ..observed
            },
            RawSweepCapture {
                stimulus_rms_dbfs: -20.0,
                ..observed
            },
            RawSweepCapture {
                context: HardwareContext {
                    configuration_epoch: 4,
                    ..observed.context
                },
                ..observed
            },
            RawSweepCapture {
                bins: &[bin(101.0, Some(-3.0), Some(-0.1), None)],
                ..observed
            },
        ] {
            assert_eq!(
                subtract_interface_response(mismatch, Some(baseline)),
                Err(HardwareResponseError::Uncalibrated)
            );
        }
        assert_eq!(
            subtract_interface_response(baseline.capture, Some(baseline)),
            Err(HardwareResponseError::ReusedCapture)
        );
    }
}
