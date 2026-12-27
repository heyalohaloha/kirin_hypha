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
    // The interpolator is late by some samples: without this the peak next
    // to the end of the capture is never read.
    if let Some(peak) = meter.true_peak_at_cutoff() {
        capture_true_peak_dbtp = Some(capture_true_peak_dbtp.map_or(peak, |max| max.max(peak)));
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
    if !crate::engine::metric_rate_supported(rate_hz, crate::engine::RateMetric::Loudness) {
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
    fn static_pcm_edge_cases_do_not_fabricate_loudness_or_clip_metadata() {
        const RATE: u32 = 48_000;
        for layout in [LayoutId::Mono, LayoutId::Stereo] {
            let channels = ChannelLayout::by_id(layout).channel_count();
            let mut samples = vec![0.0_f32; RATE as usize * channels];
            let silence = capture_level(RATE, layout, &samples).unwrap();
            assert!(
                silence.final_lufs_m.is_none()
                    && silence.capture_true_peak_dbtp.is_none()
                    && silence.sample_peak_dbfs.is_none()
            );
            assert!(capture_integrated_level(RATE, layout, &samples).is_none());
            for bad in [f32::NAN, f32::INFINITY, f32::NEG_INFINITY] {
                samples[1] = bad;
                assert_eq!(
                    capture_level(RATE, layout, &samples),
                    Err(ProbeLevelError::InvalidCapture)
                );
                assert!(capture_integrated_level(RATE, layout, &samples).is_none());
            }
            samples.fill(f32::from_bits(1));
            let tiny = capture_level(RATE, layout, &samples).unwrap();
            assert!(tiny.final_lufs_m.is_none());
            assert!(tiny
                .sample_peak_dbfs
                .is_none_or(|peak| peak.is_finite() && peak < -700.0));
            for constant in [true, false] {
                for (i, x) in samples.iter_mut().enumerate() {
                    let frame = i / channels;
                    *x = if channels == 2 && i % channels == 1 {
                        0.0
                    } else if !constant && (frame / 24).is_multiple_of(2) {
                        -1.0
                    } else {
                        1.0
                    };
                }
                let result = capture_level(RATE, layout, &samples).unwrap();
                assert_eq!(result.sample_peak_dbfs, Some(0.0));
                assert!(result.capture_true_peak_dbtp.is_none_or(f64::is_finite));
            }
        }
    }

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
            .chain(std::iter::once(&[0.0_f32; 4800]))
            .map(|block| direct.analyze(block).unwrap())
            .collect();
        let reference_tp = reference
            .iter()
            .filter_map(|frame| frame.true_peak)
            .reduce(f64::max)
            .unwrap();
        assert!((measured_tp - reference_tp).abs() <= 1e-9);
        assert!(measured_tp > sample_peak);
        assert_eq!(result.final_lufs_m, reference[reference.len() - 2].lufs_m);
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
        let tail = engine.push(&[0.0; 9_600]).unwrap();
        let expected_tp = per_block
            .iter()
            .chain(std::iter::once(&tail))
            .filter_map(|r| r.true_peak)
            .reduce(f64::max)
            .unwrap();
        assert!((actual.capture_true_peak_dbtp.unwrap() - expected_tp).abs() <= 1e-12);
        let expected_m = per_block.last().unwrap().lufs_m.unwrap();
        assert!((actual.final_lufs_m.unwrap() - expected_m).abs() <= 1e-12);
    }

    #[test]
    fn the_interpolator_tail_of_a_stopped_capture_is_read() {
        // Silence with the last two samples at 0.5. The value between them
        // appears only after the last sample has passed through the filter.
        for rate in [44_100_u32, 48_000, 88_200, 96_000, 176_400] {
            let aperture = (rate as usize + 5) / 10;
            let mut x = vec![0.0_f32; aperture * 5];
            let n = x.len();
            x[n - 2] = 0.5;
            x[n - 1] = 0.5;
            let read = capture_level(rate, LayoutId::Mono, &x).unwrap();
            let tp = read.capture_true_peak_dbtp.unwrap();
            // Midpoint of the 4x filter: 0.5 * (4/pi) * cos^2(pi/24).
            let floor = 20.0
                * (2.0 / std::f64::consts::PI * (std::f64::consts::PI / 24.0).cos().powi(2))
                    .log10();
            assert!(tp >= floor - 1e-5, "{rate}: {tp} < {floor}");
            // Another route to the same number: feed real silence after it.
            x.extend(std::iter::repeat_n(0.0, aperture));
            let flushed = capture_level(rate, LayoutId::Mono, &x).unwrap();
            assert!(
                (tp - flushed.capture_true_peak_dbtp.unwrap()).abs() < 1e-9,
                "{rate}"
            );
        }
    }

    /// A quarter-rate sine at 45 degrees: samples at -3.01 dB, waveform at
    /// 0 dB. Edges are faded so only the steady part decides the maximum.
    fn quarter_rate_true_peak(rate: u32) -> f64 {
        let n = ((rate as usize + 5) / 10) * 5;
        let edge = rate as usize / 100;
        let x: Vec<f32> = (0..n)
            .map(|i| {
                let fade = (i.min(n - 1 - i) as f64 / edge as f64).min(1.0);
                let phase = std::f64::consts::FRAC_PI_2 * (i % 4) as f64;
                (fade * (phase + std::f64::consts::FRAC_PI_4).sin()) as f32
            })
            .collect();
        let read = capture_level(rate, LayoutId::Mono, &x).unwrap();
        read.capture_true_peak_dbtp.unwrap()
    }

    #[test]
    fn quarter_rate_true_peak_is_read_between_the_samples() {
        for rate in [44_100, 48_000, 88_200, 96_000, 176_400] {
            // A 2x filter still has a phase at the midpoint, a little high.
            let tp = quarter_rate_true_peak(rate);
            assert!((-0.1..=0.2).contains(&tp), "{rate}: {tp}");
        }
    }

    // Oversampled 4x at every rate; without it 192 kHz reads the sample peak, -3.01 dB.
    #[test]
    fn quarter_rate_true_peak_is_read_at_192_khz() {
        let tp = quarter_rate_true_peak(192_000);
        assert!((-0.1..=0.2).contains(&tp), "{tp}");
    }

    /// Numbers audit 1, counter-example 9: the quarter-rate test tone at
    /// 192 kHz was read at -3.0103 dBTP; its peak is 0 dBTP.
    #[test]
    fn numbers1_counter_9_quarter_rate_peak_at_every_rate() {
        for rate in [44_100, 48_000, 88_200, 96_000, 176_400, 192_000] {
            let tp = quarter_rate_true_peak(rate);
            println!("NUM1\t9\t{rate}\ttrue_peak_dBTP\t{tp:.4}\ttruth 0\tdiff {tp:.4}");
            assert!((-0.1..=0.2).contains(&tp), "{rate}: {tp}");
        }
    }
}
