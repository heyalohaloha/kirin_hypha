//! 音が欠けた後は、前の窓の FREQ・SPACE を今の値として出さない（N1902）。

use super::*;

#[test]
fn n1902_one_nonfinite_frame_cannot_leave_previous_mid_side_as_current() {
    for rate in [44100, 48000, 88200, 96000, 176400, 192000] {
        for bad_lane in 0..2 {
            let runtime = SpectrumRuntime::new(rate, ChannelLayout::stereo());
            assert!(runtime.set_mid_side_enabled(true));
            assert!(runtime.set_enabled(true));
            let layout = crate::spectrum::SpectrumLayout::new(rate).unwrap();
            let cadence = rate as usize / crate::spectrum::SPECTRUM_PRESENTATION_HZ as usize;
            let count = layout.aperture_samples.div_ceil(cadence) * cadence;
            let pcm = |start: i64, len: usize, amp: f32| -> Vec<f32> {
                (0..len)
                    .flat_map(|i| {
                        let phase =
                            std::f32::consts::TAU * 1000. * (start + i as i64) as f32 / rate as f32;
                        [phase.sin() * amp, -phase.sin() * amp]
                    })
                    .collect()
            };
            assert!(runtime.push_block_from_audio(&pcm(0, count, 0.5), 2, Some(0)));
            assert!(runtime.wait_for_input_for_test(Duration::from_secs(10)));
            assert!(runtime.try_mid_side_frame().flatten().is_some());
            let mut bad = [0.0_f32; 2];
            bad[bad_lane] = f32::NAN;
            assert!(runtime.push_block_from_audio(&bad, 2, Some(count as i64)));
            assert!(runtime.wait_for_input_for_test(Duration::from_secs(10)));
            assert!(
                runtime.try_mid_side_frame().flatten().is_none(),
                "{rate} lane {bad_lane}: stale aperture"
            );
            let start = count as i64 + 1;
            assert!(runtime.push_block_from_audio(
                &pcm(start, count + cadence, 0.125),
                2,
                Some(start)
            ));
            assert!(runtime.wait_for_input_for_test(Duration::from_secs(10)));
            let fresh = runtime
                .try_mid_side_frame()
                .flatten()
                .expect("complete post-gap window");
            assert!(fresh.presentation_end_samples() >= start + layout.aperture_samples as i64);
            runtime.shutdown_and_join();
        }
    }
}

fn n1902_prime_spectrum(mid_side: bool) -> (std::sync::Arc<SpectrumRuntime>, i64) {
    let runtime = SpectrumRuntime::new(48_000, ChannelLayout::stereo());
    assert!(runtime.set_mid_side_enabled(mid_side));
    assert!(runtime.set_enabled(true));
    let end = push_one_view_aperture(&runtime, &[0.5, -0.5], 0);
    assert!(runtime.wait_for_input_for_test(Duration::from_secs(10)));
    (runtime, end)
}

#[test]
fn n1902_one_infinite_sample_withdraws_full_spectrum() {
    let (runtime, end) = n1902_prime_spectrum(false);
    assert!(runtime
        .try_history()
        .and_then(|h| h.newest().cloned())
        .is_some());
    assert!(runtime.push_block_from_audio(&[f32::INFINITY, 0.0], 2, Some(end)));
    assert!(runtime.wait_for_input_for_test(Duration::from_secs(10)));
    assert!(runtime
        .try_history()
        .and_then(|h| h.newest().cloned())
        .is_none());
    runtime.shutdown_and_join();
}

#[test]
fn n1902_one_nan_withdraws_full_spectrum_before_new_aperture() {
    let (runtime, end) = n1902_prime_spectrum(false);
    assert!(runtime.push_block_from_audio(&[0.0, f32::NAN], 2, Some(end)));
    assert!(runtime.wait_for_input_for_test(Duration::from_secs(10)));
    assert!(runtime.push_block_from_audio(&[0.1; 64], 2, Some(end + 1)));
    assert!(runtime.wait_for_input_for_test(Duration::from_secs(10)));
    assert!(runtime
        .try_history()
        .and_then(|h| h.newest().cloned())
        .is_none());
    runtime.shutdown_and_join();
}

#[test]
fn n1902_loop_wrap_is_not_a_nonfinite_gap() {
    let (runtime, _) = n1902_prime_spectrum(true);
    let before = runtime.try_mid_side_frame().flatten().unwrap();
    assert!(runtime.push_block_from_audio(&[0.1; 64], 2, Some(0)));
    assert!(runtime.wait_for_input_for_test(Duration::from_secs(10)));
    // Existing policy retains the last ordinary observation while a new
    // loop aperture fills. It is not a proof for comparing another loop.
    let after = runtime.try_mid_side_frame().flatten().unwrap();
    assert_eq!(
        after.presentation_end_samples(),
        before.presentation_end_samples()
    );
    runtime.shutdown_and_join();
}

#[test]
fn n1902_complete_post_gap_window_reads_fourfold_amplitude_difference() {
    let (runtime, end) = n1902_prime_spectrum(false);
    let peak = |frames: &SpectrumRuntime| {
        frames
            .try_history()
            .and_then(|h| h.newest().cloned())
            .unwrap()
            .dbfs
            .iter()
            .copied()
            .fold(f32::NEG_INFINITY, f32::max)
    };
    let before = peak(&runtime);
    assert!(runtime.push_block_from_audio(&[f32::NAN, 0.], 2, Some(end)));
    assert!(runtime.wait_for_input_for_test(Duration::from_secs(10)));
    // Fresh block begins one sample after the invalid frame.
    let fresh_end = push_one_view_aperture(&runtime, &[0.125, -0.125], end + 1);
    assert!(runtime.wait_for_input_for_test(Duration::from_secs(10)));
    let fresh = runtime
        .try_history()
        .and_then(|h| h.newest().cloned())
        .unwrap();
    assert!(fresh.presentation_end_samples >= end + 1 + 4096);
    assert!(fresh.presentation_end_samples <= fresh_end);
    let delta = peak(&runtime) - before;
    assert!((delta + 20. * 4.0_f32.log10()).abs() < 0.1, "{delta}");
    runtime.shutdown_and_join();
}

#[test]
fn n1902_one_local_render_sample_gap_withdraws_old_mid_side() {
    let runtime = SpectrumRuntime::new(48_000, ChannelLayout::stereo());
    assert!(runtime.set_mid_side_enabled(true));
    assert!(runtime.set_enabled(true));
    let pcm: Vec<f32> = (0..4800)
        .flat_map(|i| {
            let x = (std::f32::consts::TAU * 1000. * i as f32 / 48000.).sin() * 0.25;
            [x, -x]
        })
        .collect();
    assert!(runtime.push_block_from_audio_with_clock(
        &pcm,
        2,
        Some(SpectrumInputClock::LocalRender(0))
    ));
    assert!(runtime.wait_for_input_for_test(Duration::from_secs(10)));
    assert!(runtime.try_mid_side_frame().flatten().is_some());
    assert!(runtime.push_block_from_audio_with_clock(
        &[0.1; 64],
        2,
        Some(SpectrumInputClock::LocalRender(4801))
    ));
    assert!(runtime.wait_for_input_for_test(Duration::from_secs(10)));
    assert!(runtime.try_mid_side_frame().flatten().is_none());
    runtime.shutdown_and_join();
}

#[test]
fn n1902_project_forward_position_change_keeps_existing_mid_side_policy() {
    let (runtime, end) = n1902_prime_spectrum(true);
    assert!(runtime.push_block_from_audio(&[0.1; 64], 2, Some(end + 1)));
    assert!(runtime.wait_for_input_for_test(Duration::from_secs(10)));
    assert!(runtime.try_mid_side_frame().flatten().is_some());
    runtime.shutdown_and_join();
}
