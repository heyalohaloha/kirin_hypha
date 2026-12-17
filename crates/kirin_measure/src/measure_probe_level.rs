//! U27 level readback from an already captured measurement clip.
//! This path cannot render or modify plugin audio.
use crate::absolute_level::AbsoluteLevelAnalyzer;
use crate::channel_layout::{ChannelLayout, LayoutId};

#[derive(Clone, Copy, Debug, PartialEq)]
pub struct ProbeLevel {
    pub final_lufs_m: Option<f64>,
    pub capture_true_peak_dbtp: Option<f64>,
    pub sample_peak_dbfs: Option<f64>,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum ProbeLevelError {
    InvalidCapture,
    MeterUnavailable,
}

/// Uses the identical 100 ms aperture and BS.1770 implementation as the
/// absolute meter. Only complete captures enter; no zero-padding of missing data.
pub fn capture_level(
    rate_hz: u32,
    layout_id: LayoutId,
    interleaved: &[f32],
) -> Result<ProbeLevel, ProbeLevelError> {
    if !(8_000..=384_000).contains(&rate_hz)
        || !matches!(layout_id, LayoutId::Mono | LayoutId::Stereo)
        || interleaved.iter().any(|value| !value.is_finite())
    {
        return Err(ProbeLevelError::InvalidCapture);
    }
    let layout = ChannelLayout::by_id(layout_id);
    let aperture = ((rate_hz as usize + 5) / 10) * layout.channel_count();
    if interleaved.len() < aperture * 4
        || interleaved.len() > aperture * 100
        || !interleaved.len().is_multiple_of(aperture)
    {
        return Err(ProbeLevelError::InvalidCapture);
    }
    let mut meter = AbsoluteLevelAnalyzer::new(rate_hz, layout)
        .map_err(|_| ProbeLevelError::MeterUnavailable)?;
    let mut final_lufs_m = None;
    let mut capture_true_peak_dbtp: Option<f64> = None;
    for block in interleaved.chunks_exact(aperture) {
        let frame = meter
            .analyze(block)
            .map_err(|_| ProbeLevelError::MeterUnavailable)?;
        final_lufs_m = frame.lufs_m;
        if let Some(peak) = frame.true_peak {
            capture_true_peak_dbtp = Some(capture_true_peak_dbtp.map_or(peak, |max| max.max(peak)));
        }
    }
    let sample_peak = interleaved.iter().map(|v| v.abs()).fold(0.0, f32::max);
    Ok(ProbeLevel {
        final_lufs_m,
        capture_true_peak_dbtp,
        sample_peak_dbfs: (sample_peak > 0.0).then(|| 20.0 * f64::from(sample_peak).log10()),
    })
}

/// BS.1770 absolute and relative gates over the complete real clip. This is not
/// the last 400 ms momentary reading. Missing or ungated output stays absent.
pub fn capture_integrated_level(
    rate_hz: u32,
    layout: LayoutId,
    interleaved: &[f32],
) -> Option<f64> {
    use ebur128::{EbuR128, Mode};
    let channels = match layout {
        LayoutId::Mono => 1usize,
        LayoutId::Stereo => 2,
        _ => return None,
    };
    if !(8_000..=384_000).contains(&rate_hz)
        || !interleaved.len().is_multiple_of(channels)
        || !(rate_hz.div_ceil(10) as usize * 4..=rate_hz as usize * 10)
            .contains(&(interleaved.len() / channels))
        || !interleaved.iter().all(|x| x.is_finite())
    {
        return None;
    }
    let mut meter = EbuR128::new(channels as u32, rate_hz, Mode::I).ok()?;
    meter.add_frames_f32(interleaved).ok()?;
    meter.loudness_global().ok().filter(|n| n.is_finite())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn quarter_rate_45_degree_capture_keeps_true_and_sample_peaks_distinct() {
        let sample = (0.25 / std::f64::consts::SQRT_2) as f32;
        let mut captured: Vec<_> = [sample, -sample, -sample, sample]
            .into_iter()
            .cycle()
            .take(48_000)
            .collect();
        let result = capture_level(48_000, LayoutId::Mono, &captured).unwrap();
        assert!((result.sample_peak_dbfs.unwrap() - 20.0 * f64::from(sample).log10()).abs() < 1e-9);
        let measured_tp = result.capture_true_peak_dbtp.unwrap();
        let sample_peak = result.sample_peak_dbfs.unwrap();
        // The ideal infinite sinusoid differs by 3.0103 dB, but a finite
        // capture also has interpolation at its boundaries. Compare the
        // whole-capture maximum against the existing production meter.
        let model = ChannelLayout::by_id(LayoutId::Mono);
        let mut direct = AbsoluteLevelAnalyzer::new(48_000, model).unwrap();
        let reference: Vec<_> = captured
            .as_chunks::<4800>()
            .0
            .iter()
            .map(|block| direct.analyze(block).unwrap())
            .collect();
        let reference_tp = reference
            .iter()
            .filter_map(|frame| frame.true_peak)
            .reduce(f64::max)
            .unwrap();
        assert_eq!(measured_tp, reference_tp);
        assert!(measured_tp > sample_peak);
        assert_eq!(result.final_lufs_m, reference.last().unwrap().lufs_m);
        captured.pop();
        assert_eq!(
            capture_level(48_000, LayoutId::Mono, &captured),
            Err(ProbeLevelError::InvalidCapture)
        );
    }
    #[test]
    fn deterministic_stereo_pink_capture_matches_existing_full_meter() {
        use crate::measure_probe_signal::{Probe, ProbePlan};
        let pink = ProbePlan {
            rate_hz: 48_000,
            seed: 23,
            sync_peak_dbfs: None,
            probe: Probe::Pink {
                frames: 48_000,
                peak_dbfs: -18.0,
            },
        }
        .build_offline()
        .unwrap();
        let input = pink
            .samples()
            .iter()
            .flat_map(|&v| [v * 0.3, -v])
            .collect::<Vec<_>>();
        let actual = capture_level(48_000, LayoutId::Stereo, &input).unwrap();
        let mut engine =
            crate::MeasureEngine::new(48_000, ChannelLayout::by_id(LayoutId::Stereo)).unwrap();
        let per_block = input
            .as_chunks::<9_600>()
            .0
            .iter()
            .map(|chunk| {
                let f64s = chunk.iter().map(|&v| f64::from(v)).collect::<Vec<_>>();
                engine.push(&f64s).unwrap()
            })
            .collect::<Vec<_>>();
        let expected_tp = per_block
            .iter()
            .filter_map(|r| r.true_peak)
            .reduce(f64::max)
            .unwrap();
        assert!((actual.capture_true_peak_dbtp.unwrap() - expected_tp).abs() <= 1e-12);
        let expected_m = per_block.last().unwrap().lufs_m.unwrap();
        assert!((actual.final_lufs_m.unwrap() - expected_m).abs() <= 1e-12);
    }
}
