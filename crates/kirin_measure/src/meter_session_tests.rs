use super::*;

const SR: u32 = 48_000;

fn stereo_sine(seconds: f64, amplitude: f64) -> Vec<f64> {
    let frames = (seconds * SR as f64).round() as usize;
    let mut samples = Vec::with_capacity(frames * 2);
    for frame in 0..frames {
        let sample =
            amplitude * (2.0 * std::f64::consts::PI * 1_000.0 * frame as f64 / SR as f64).sin();
        samples.extend_from_slice(&[sample, sample]);
    }
    samples
}

fn stereo_constant(left: f64, right: f64) -> Vec<f64> {
    [left, right]
        .into_iter()
        .cycle()
        .take(SR as usize / 10 * 2)
        .collect()
}

fn close(left: Option<f64>, right: Option<f64>, tolerance: f64) -> bool {
    match (left, right) {
        (Some(a), Some(b)) => (a - b).abs() <= tolerance,
        (None, None) => true,
        _ => false,
    }
}

fn project_clock(position_samples: i64, epoch: u64) -> MeterClockStart {
    MeterClockStart {
        position_samples: Some(position_samples),
        epoch: Some(epoch),
        source: crate::CaptureClockSource::ProjectTimeline,
        ..MeterClockStart::default()
    }
}

#[test]
fn five_one_meter_session_keeps_role_local_peaks_and_clip_history() {
    let layout = ChannelLayout::by_id(crate::channel_layout::LayoutId::Surround5_1);
    let mut session = MeterSession::new_in_epoch(SR, layout, 17).unwrap();
    let frame = [0.10, 0.20, 0.30, 0.40, 0.50, 1.00];
    let samples: Vec<f64> = frame
        .into_iter()
        .cycle()
        .take(SR as usize / 10 * frame.len())
        .collect();
    assert!(session.push_active_at(&samples, project_clock(0, 1)));

    let snapshot = session.snapshot();
    assert_eq!(snapshot.measurement_epoch, 17);
    assert_eq!(snapshot.layout, layout);
    assert_eq!(snapshot.stereo.channels, 6);
    assert!(snapshot.stereo.sample_peak_dbfs[..6]
        .iter()
        .all(Option::is_some));
    assert!(snapshot.stereo.sample_peak_dbfs[6..]
        .iter()
        .all(Option::is_none));
    assert_eq!(snapshot.stereo.clip_events[..6], [0, 0, 0, 0, 0, 1]);
    assert!(snapshot.stereo.correlation.is_none());

    let history = session.recent_history(MeterHistoryResolution::Hz10, 1);
    assert_eq!(history.len(), 1);
    assert_eq!(history[0].clip_event_count[..6], [0, 0, 0, 0, 0, 1]);
    assert!(history[0].clip_event_count[6..]
        .iter()
        .all(|count| *count == 0));
}

#[test]
fn starts_empty_and_only_active_audio_advances_time() {
    let mut session = MeterSession::new(SR, ChannelLayout::stereo()).unwrap();
    let initial = session.snapshot();
    assert_eq!(initial.state, MeterSessionState::Empty);
    assert_eq!(initial.generation, 1);
    assert_eq!(initial.active_frames, 0);
    assert_eq!(initial.active_seconds(), 0.0);
    assert!(initial.max_lufs_m.is_none());

    assert!(session.push_active(&stereo_sine(0.5, 0.25)));
    let active = session.snapshot();
    assert_eq!(active.state, MeterSessionState::Active);
    assert_eq!(active.active_frames, SR as u64 / 2);
    assert!((active.active_seconds() - 0.5).abs() < 1.0e-12);

    session.pause();
    let paused = session.snapshot();
    assert_eq!(paused.state, MeterSessionState::Paused);
    assert_eq!(paused.active_frames, active.active_frames);
    assert!(session.push_active(&stereo_sine(0.25, 0.25)));
    assert_eq!(session.snapshot().state, MeterSessionState::Active);
    assert_eq!(session.snapshot().active_frames, SR as u64 * 3 / 4);
}

#[test]
fn publication_exposes_only_complete_replacements_and_never_waits_for_writer() {
    let mut session = MeterSession::new(SR, ChannelLayout::stereo()).unwrap();
    let publication = MeterSessionPublication::new(session.snapshot());
    assert_eq!(
        publication.try_snapshot().unwrap().state,
        MeterSessionState::Empty
    );

    assert!(session.push_active(&stereo_constant(0.25, 0.25)));
    publication.publish(session.snapshot());
    let active = publication.try_snapshot().unwrap();
    assert_eq!(active.state, MeterSessionState::Active);
    assert_eq!(active.observed_frames, SR as u64 / 10);

    publication.while_busy_for_test(|| assert!(publication.try_snapshot().is_none()));
    assert_eq!(
        publication.try_snapshot().unwrap().observed_frames,
        SR as u64 / 10
    );
}

#[test]
fn an_active_meter_that_stops_advancing_is_stalled_not_live() {
    let mut session = MeterSession::new(SR, ChannelLayout::stereo()).unwrap();
    let start = std::time::Instant::now();
    let publication = MeterSessionPublication::new(session.snapshot());
    assert!(session.push_active(&stereo_constant(0.25, 0.25)));
    publication.publish_at(session.snapshot(), start);
    let later = start + METER_STALL_AFTER;
    assert!(!publication.stalled_at(later - std::time::Duration::from_millis(1)));
    // The same observation published again is no progress; new frames are.
    publication.publish_at(
        session.snapshot(),
        start + std::time::Duration::from_millis(900),
    );
    assert!(
        publication.stalled_at(later),
        "an ACTIVE meter frozen for 1 s"
    );
    assert!(session.push_active(&stereo_constant(0.25, 0.25)));
    publication.publish_at(session.snapshot(), later);
    assert!(!publication.stalled_at(later + std::time::Duration::from_millis(500)));
    // A paused meter is HOLD by its own state, never a stall.
    session.pause();
    publication.publish_at(session.snapshot(), later);
    assert!(!publication.stalled_at(later + METER_STALL_AFTER * 10));
    publication.while_busy_for_test(|| {
        assert!(
            !publication.stalled_at(later + METER_STALL_AFTER * 10),
            "busy is no evidence"
        );
    });
}

#[test]
fn integrated_lra_peak_and_plr_share_one_session_fact() {
    let samples = stereo_sine(12.0, 0.5);
    let mut reference = MeasureEngine::new(SR, ChannelLayout::stereo()).unwrap();
    let _ = reference.push(&samples);
    let expected = reference.finalize();

    let mut session = MeterSession::new(SR, ChannelLayout::stereo()).unwrap();
    for chunk in samples.chunks(SR as usize / 5) {
        assert!(session.push_active(chunk));
    }
    let actual = session.snapshot();
    assert!(close(actual.summary.lufs_i, expected.lufs_i, 1.0e-12));
    assert!(close(actual.summary.lra, expected.lra, 1.0e-12));
    assert!(close(
        actual.summary.max_true_peak,
        expected.max_true_peak,
        1.0e-12
    ));
    let expected_plr = expected
        .max_true_peak
        .zip(expected.lufs_i)
        .map(|(peak, integrated)| peak - integrated);
    assert!(close(actual.plr, expected_plr, 1.0e-12));
}

#[test]
fn reset_is_the_only_explicit_discard_boundary() {
    let mut session = MeterSession::new(SR, ChannelLayout::stereo()).unwrap();
    assert!(session.push_active(&stereo_sine(1.0, 0.5)));
    session.pause();
    let before = session.snapshot();
    session.reset();
    let reset = session.snapshot();
    assert_eq!(reset.generation, before.generation + 1);
    assert_eq!(reset.state, MeterSessionState::Empty);
    assert_eq!(reset.active_frames, 0);
    assert!(reset.summary.lufs_i.is_none());
    assert!(reset.summary.lra.is_none());
    assert!(reset.summary.max_true_peak.is_none());
    assert!(reset.max_lufs_m.is_none());
    assert!(reset.plr.is_none());
}

#[test]
fn peak_clip_clear_does_not_discard_meter_session_truth() {
    let mut session = MeterSession::new(SR, ChannelLayout::stereo()).unwrap();
    assert!(session.push_active(&stereo_constant(1.1, 0.4)));
    let before = session.snapshot();
    let history_before = session.recent_history(MeterHistoryResolution::Hz10, 20);
    assert!(before.stereo.clip_events.iter().any(|count| *count > 0));
    assert!(before.stereo.max_true_peak_dbtp[..2]
        .iter()
        .all(Option::is_some));

    session.clear_peak_clip_holds();
    let cleared = session.snapshot();
    assert_eq!(cleared.generation, before.generation);
    assert_eq!(cleared.state, before.state);
    assert_eq!(cleared.active_frames, before.active_frames);
    assert_eq!(cleared.observed_frames, before.observed_frames);
    assert_eq!(cleared.summary.lufs_i, before.summary.lufs_i);
    assert_eq!(cleared.summary.lra, before.summary.lra);
    assert_eq!(cleared.summary.max_true_peak, before.summary.max_true_peak);
    assert_eq!(cleared.current.lufs_m, before.current.lufs_m);
    assert_eq!(cleared.current.lufs_s, before.current.lufs_s);
    assert_eq!(cleared.current.true_peak, before.current.true_peak);
    assert_eq!(cleared.max_lufs_m, before.max_lufs_m);
    assert_eq!(cleared.stereo.clip_events, before.stereo.clip_events);
    assert!(cleared.stereo.clip_latched.iter().all(|latched| !latched));
    assert!(cleared
        .stereo
        .max_true_peak_dbtp
        .iter()
        .all(Option::is_none));
    assert_eq!(
        session.recent_history(MeterHistoryResolution::Hz10, 20),
        history_before
    );

    assert!(session.push_active(&stereo_constant(1.1, 0.4)));
    let relatched = session.snapshot();
    assert_eq!(relatched.stereo.clip_events[..2], [1, 0]);
    assert_eq!(relatched.stereo.clip_latched[..2], [true, false]);
    assert!(relatched.stereo.max_true_peak_dbtp[0].is_some());
    let history_after = session.recent_history(MeterHistoryResolution::Hz10, 20);
    let clip_event_totals = history_after.iter().fold(
        [0_u32; crate::channel_layout::MAX_ABI_CHANNELS],
        |mut totals, entry| {
            for (total, count) in totals.iter_mut().zip(entry.clip_event_count) {
                *total += count;
            }
            totals
        },
    );
    assert_eq!(clip_event_totals[..2], [1, 0]);
    assert!(clip_event_totals[2..].iter().all(|count| *count == 0));
}

#[test]
fn maximum_momentary_is_an_official_session_fact_until_explicit_reset() {
    let loud = stereo_sine(1.0, 0.5);
    let quiet = stereo_sine(1.0, 0.05);
    let mut reference = MeasureEngine::new(SR, ChannelLayout::stereo()).unwrap();
    let _ = reference.push(&loud);
    let expected = reference.max_lufs_m();

    let mut session = MeterSession::new(SR, ChannelLayout::stereo()).unwrap();
    assert!(session.push_active(&loud));
    let loudest = session.snapshot().max_lufs_m;
    assert!(close(loudest, expected, 1.0e-12));

    session.pause();
    assert!(close(session.snapshot().max_lufs_m, loudest, 1.0e-12));
    assert!(session.push_active(&quiet));
    assert!(close(session.snapshot().max_lufs_m, loudest, 1.0e-12));

    session.reset();
    assert!(session.snapshot().max_lufs_m.is_none());
}

#[test]
fn maximum_momentary_never_runs_ahead_of_the_public_observation_boundary() {
    let mut session = MeterSession::new(SR, ChannelLayout::stereo()).unwrap();
    assert!(session.push_active(&stereo_sine(1.0, 0.05)));
    let complete = session.snapshot();

    assert!(session.push_active(&stereo_sine(0.05, 0.9)));
    let partial = session.snapshot();
    assert_eq!(partial.observed_frames, complete.observed_frames);
    assert!(close(partial.max_lufs_m, complete.max_lufs_m, 1.0e-12));

    assert!(session.push_active(&stereo_sine(0.05, 0.9)));
    let next_complete = session.snapshot();
    assert_eq!(
        next_complete.observed_frames,
        complete.observed_frames + SR as u64 / 10
    );
    assert!(next_complete.max_lufs_m.unwrap() > complete.max_lufs_m.unwrap());
}

#[test]
fn malformed_input_fails_without_partial_session_mutation() {
    let mut session = MeterSession::new(SR, ChannelLayout::stereo()).unwrap();
    assert!(!session.push_active(&[]));
    assert!(!session.push_active(&[0.0]));
    assert!(!session.push_active(&[0.0, f64::NAN]));
    let snapshot = session.snapshot();
    assert_eq!(snapshot.state, MeterSessionState::Empty);
    assert_eq!(snapshot.active_frames, 0);
}

#[test]
fn history_timestamps_new_channel_clip_runs_at_the_exact_observation() {
    let mut session = MeterSession::new(SR, ChannelLayout::stereo()).unwrap();
    assert!(session.push_active_at(&stereo_constant(1.0, 0.5), project_clock(0, 1)));
    assert!(session.push_active_at(&stereo_constant(0.5, 0.5), project_clock(4_800, 1)));
    assert!(session.push_active_at(&stereo_constant(0.5, -1.0), project_clock(9_600, 1)));

    let history = session.recent_history(MeterHistoryResolution::Hz10, 10);
    assert_eq!(history.len(), 3);
    assert_eq!(history[0].last_timeline_endpoint_samples, Some(4_800));
    assert_eq!(history[0].clip_event_count[..2], [1, 0]);
    assert!(history[0].clip_event_count[2..]
        .iter()
        .all(|count| *count == 0));
    assert!(history[1].clip_event_count.iter().all(|count| *count == 0));
    assert_eq!(history[2].last_timeline_endpoint_samples, Some(14_400));
    assert_eq!(history[2].clip_event_count[..2], [0, 1]);
    assert!(history[2].clip_event_count[2..]
        .iter()
        .all(|count| *count == 0));
}

#[test]
fn channel_and_stereo_facts_do_not_depend_on_caller_chunking() {
    let mut samples = stereo_sine(3.2, 0.5);
    for frame in (SR as usize / 2)..(SR as usize / 2 + 37) {
        samples[frame * 2] = 1.1;
    }
    let mut whole = MeterSession::new(SR, ChannelLayout::stereo()).unwrap();
    assert!(whole.push_active(&samples));

    let mut chunked = MeterSession::new(SR, ChannelLayout::stereo()).unwrap();
    for chunk in samples.chunks(742) {
        assert!(chunked.push_active(chunk));
    }
    let whole_history = whole.recent_history(MeterHistoryResolution::Hz10, 100);
    let chunked_history = chunked.recent_history(MeterHistoryResolution::Hz10, 100);
    assert_eq!(whole_history.len(), chunked_history.len());
    for (whole_point, chunked_point) in whole_history.iter().zip(&chunked_history) {
        assert!(close(whole_point.psr.mean, chunked_point.psr.mean, 1.0e-12));
    }
    let whole = whole.snapshot();
    let chunked = chunked.snapshot();
    assert_eq!(whole.observed_frames, chunked.observed_frames);
    assert_eq!(whole.stereo.clip_events, chunked.stereo.clip_events);
    for channel in 0..2 {
        assert!(close(
            whole.stereo.sample_peak_hold_dbfs[channel],
            chunked.stereo.sample_peak_hold_dbfs[channel],
            1.0e-12
        ));
        assert!(close(
            whole.stereo.max_true_peak_dbtp[channel],
            chunked.stereo.max_true_peak_dbtp[channel],
            1.0e-12
        ));
    }
    assert!(close(
        whole.stereo.balance_db,
        chunked.stereo.balance_db,
        1.0e-12
    ));
    assert!(close(
        whole.stereo.correlation,
        chunked.stereo.correlation,
        1.0e-12
    ));
    assert!(close(whole.plr, chunked.plr, 1.0e-12));
    assert!(close(whole.max_lufs_m, chunked.max_lufs_m, 1.0e-12));
}

#[test]
fn history_retains_exact_and_multi_resolution_facts_while_editor_is_absent() {
    let samples = stereo_sine(3.2, 0.5);
    let mut session = MeterSession::new(SR, ChannelLayout::stereo()).unwrap();
    let mut position = 120_000_i64;
    for chunk in samples.chunks(742) {
        assert!(session.push_active_at(chunk, project_clock(position, 9)));
        position += (chunk.len() / 2) as i64;
    }
    let exact = session.recent_history(MeterHistoryResolution::Hz10, 100);
    assert_eq!(exact.len(), 32);
    assert_eq!(exact[0].last_observed_frames, 4_800);
    assert_eq!(exact[0].last_timeline_endpoint_samples, Some(124_800));
    assert_eq!(exact[31].last_observed_frames, 153_600);
    assert_eq!(exact[31].last_timeline_endpoint_samples, Some(273_600));
    // Each exact point carries the PSR of the same 100 ms observation the Session shows now.
    assert!(exact[31].psr.mean.is_some());
    assert!(close(
        exact[31].psr.mean,
        session.snapshot().current.psr,
        1.0e-12
    ));

    let one_second = session.recent_history(MeterHistoryResolution::Hz1, 100);
    assert_eq!(one_second.len(), 4);
    assert_eq!(one_second[0].observation_count, 10);
    assert_eq!(one_second[3].observation_count, 2);
    assert!(one_second[0].psr.mean.is_none());
    assert!(one_second[3].psr.mean.is_some());
    let ten_seconds = session.recent_history(MeterHistoryResolution::Hz0_1, 100);
    assert_eq!(ten_seconds.len(), 1);
    assert_eq!(ten_seconds[0].observation_count, 32);

    session.reset();
    assert!(session
        .recent_history(MeterHistoryResolution::Hz10, 100)
        .is_empty());
}

#[test]
fn history_never_joins_one_observation_across_a_transport_jump() {
    let half_observation = stereo_sine(0.05, 0.5);
    let one_observation = stereo_sine(0.1, 0.5);
    let mut session = MeterSession::new(SR, ChannelLayout::stereo()).unwrap();
    assert!(session.push_active_at(&half_observation, project_clock(10_000, 1)));
    assert!(session.push_active_at(&half_observation, project_clock(50_000, 2)));
    assert!(session
        .recent_history(MeterHistoryResolution::Hz10, 10)
        .is_empty());

    assert!(session.push_active_at(&one_observation, project_clock(52_400, 2)));
    assert!(session
        .recent_history(MeterHistoryResolution::Hz10, 10)
        .is_empty());
    assert!(session.push_active_at(
        &stereo_sine(400.0 / SR as f64, 0.5),
        project_clock(57_200, 2)
    ));
    let history = session.recent_history(MeterHistoryResolution::Hz10, 10);
    assert_eq!(history.len(), 1);
    assert_eq!(history[0].run_id, 2);
    assert_eq!(history[0].last_timeline_endpoint_samples, Some(57_600));
}
#[path = "meter_session_gap_tests.rs"]
mod gap_tests;

#[path = "meter_session_n1880_tests.rs"]
mod n1880_tests;
