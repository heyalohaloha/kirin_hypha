use super::*;

fn stereo_tone() -> Vec<f32> {
    (0..48_000)
        .flat_map(|index| {
            let sample = (std::f32::consts::TAU * 1_000.0 * index as f32 / 48_000.0).sin() * 0.25;
            [sample, sample]
        })
        .collect()
}

#[test]
fn exact_apertures_publish_one_post_absolute_timeline_without_delta() {
    let samples = stereo_tone();
    let mut analyzer = AbsoluteContinuousAnalyzer::new(48_000, 2).unwrap();
    analyzer.reset_at_epoch(0).unwrap();
    let mut timeline = AbsoluteTimeline::default();
    for (index, aperture) in samples.chunks(9_600).enumerate() {
        assert_eq!(aperture.len(), 9_600);
        for frame in analyzer
            .analyze_aperture(aperture, (index as i64 + 1) * 4_800, 1)
            .unwrap()
        {
            assert!(timeline.push(*frame));
        }
    }
    assert_eq!(timeline.frames().len(), 10);
    let newest = timeline.newest().unwrap();
    assert!(newest.lufs_m.is_some());
    assert!(newest.true_peak.is_some());
    assert!(newest.sharpness.is_some());
}

#[test]
fn timeline_retains_exact_points_across_a_short_forward_gap() {
    let mut timeline = AbsoluteTimeline::default();
    let frame = |endpoint, epoch, generation| AbsoluteFrame {
        schema_version: ABSOLUTE_SCHEMA_VERSION,
        sample_rate: 48_000,
        aperture_samples: 4_800,
        presentation_end_samples: endpoint,
        state_epoch_samples: epoch,
        generation,
        channels: 2,
        lufs_m: Some(-20.0),
        true_peak: Some(-3.0),
        sharpness: Some(1.0),
        psb: None,
    };
    assert!(timeline.push(frame(4_800, 0, 1)));
    assert!(!timeline.push(frame(4_800, 0, 1)));
    assert!(timeline.push(frame(14_400, 9_600, 2)));
    let endpoints = timeline
        .frames()
        .map(|frame| frame.presentation_end_samples)
        .collect::<Vec<_>>();
    assert_eq!(endpoints, [4_800, 14_400]);
    assert!(
        !endpoints.contains(&9_600),
        "a missing fact must not be invented"
    );
}

#[test]
fn timeline_starts_a_new_run_on_backwards_transport_or_six_second_gap() {
    let mut timeline = AbsoluteTimeline::default();
    let frame = |endpoint, epoch, generation| AbsoluteFrame {
        schema_version: ABSOLUTE_SCHEMA_VERSION,
        sample_rate: 48_000,
        aperture_samples: 4_800,
        presentation_end_samples: endpoint,
        state_epoch_samples: epoch,
        generation,
        channels: 2,
        lufs_m: Some(-20.0),
        true_peak: Some(-3.0),
        sharpness: Some(1.0),
        psb: None,
    };
    assert!(timeline.push(frame(48_000, 0, 1)));
    assert!(timeline.push(frame(52_800, 0, 1)));
    assert!(timeline.push(frame(9_600, 4_800, 2)));
    assert_eq!(timeline.frames().len(), 1);
    assert_eq!(timeline.newest().unwrap().presentation_end_samples, 9_600);

    assert!(timeline.push(frame(297_600, 9_600, 3)));
    assert_eq!(timeline.frames().len(), 1);
    assert_eq!(timeline.newest().unwrap().presentation_end_samples, 297_600);
}

#[test]
fn sparse_source_keeps_exact_time_when_loudness_and_peak_are_below_floor() {
    let tone = stereo_tone();
    let mut samples = tone[..48_000].to_vec(); // 500 ms stereo tone.
    samples.extend(std::iter::repeat_n(0.0, 57_600)); // 600 ms stereo silence.
    let mut analyzer = AbsoluteContinuousAnalyzer::new(48_000, 2).unwrap();
    analyzer.reset_at_epoch(0).unwrap();
    let mut timeline = AbsoluteTimeline::default();
    let interleaved_aperture_samples = 9_600;
    for (index, aperture) in samples
        .chunks_exact(interleaved_aperture_samples)
        .enumerate()
    {
        let frames = analyzer
            .analyze_aperture(aperture, (index as i64 + 1) * 4_800, 1)
            .unwrap();
        assert_eq!(frames.len(), 1);
        assert!(timeline.push(frames[0]));
    }
    assert_eq!(timeline.frames().len(), 11);
    for (index, frame) in timeline.frames().enumerate() {
        assert_eq!(
            frame.presentation_end_samples,
            (index as i64 + 1) * i64::from(frame.aperture_samples)
        );
        assert!(frame.sharpness.is_some_and(f64::is_finite));
    }
    let newest = timeline.newest().unwrap();
    assert_eq!(newest.lufs_m, None);
    assert_eq!(newest.true_peak, None);
}

#[test]
#[ignore = "release-mode two-slot absolute observation performance probe"]
fn two_post_absolute_workers_fit_the_optional_analysis_budget() {
    use std::hint::black_box;
    use std::time::Instant;

    let samples = stereo_tone();
    let aperture = &samples[..9_600];
    let mut first = AbsoluteContinuousAnalyzer::new(48_000, 2).unwrap();
    let mut second = AbsoluteContinuousAnalyzer::new(48_000, 2).unwrap();
    first.reset_at_epoch(0).unwrap();
    second.reset_at_epoch(0).unwrap();
    let mut endpoint = 0i64;
    // Prime lazy CPU/runtime state before measuring sustained work. Repeated windows keep a
    // brief shared-runner deschedule from being mistaken for an analysis cost regression.
    for _ in 0..8 {
        endpoint += 4_800;
        black_box(
            first
                .analyze_aperture(black_box(aperture), endpoint, 1)
                .unwrap(),
        );
        black_box(
            second
                .analyze_aperture(black_box(aperture), endpoint, 1)
                .unwrap(),
        );
    }

    let mut trial_percent = [0.0; 5];
    let mut ratios = [0.0; 5];
    for (percent, ratio) in trial_percent.iter_mut().zip(&mut ratios) {
        let reference_ms = crate::perceptual::performance_probe::reference_ms();
        let started = Instant::now();
        for _ in 0..20 {
            endpoint += 4_800;
            black_box(
                first
                    .analyze_aperture(black_box(aperture), endpoint, 1)
                    .unwrap(),
            );
            black_box(
                second
                    .analyze_aperture(black_box(aperture), endpoint, 1)
                    .unwrap(),
            );
        }
        *percent = started.elapsed().as_secs_f64() * 1_000.0 / 20.0;
        *ratio = *percent / reference_ms;
    }
    crate::perceptual::performance_probe::report_budget(
        "two_post_absolute_workers_fit_the_optional_analysis_budget",
        trial_percent,
        ratios,
    );
}
