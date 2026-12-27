use super::*;
use crate::{CaptureClockSource, MeterClockStart};

fn clock(offset: i64) -> MeterClockStart {
    MeterClockStart {
        position_samples: Some(offset),
        epoch: Some(1),
        source: CaptureClockSource::ProjectTimeline,
        ..Default::default()
    }
}

fn audio(frames: usize, start: usize, gain: f64) -> Vec<f64> {
    (0..frames)
        .flat_map(|frame| {
            let value =
                gain * (std::f64::consts::TAU * 997.0 * (start + frame) as f64 / 48_000.0).sin();
            [value, value * 0.71]
        })
        .collect()
}

fn near(actual: Option<f64>, expected: Option<f64>) {
    match (actual, expected) {
        (Some(actual), Some(expected)) => {
            assert!((actual - expected).abs() < 1e-9, "{actual} != {expected}")
        }
        (None, None) => (),
        _ => panic!("{actual:?} != {expected:?}"),
    }
}

#[test]
fn session_stop_tail_keeps_peak_and_all_processed_summary_without_rewriting_time() {
    let mut session = MeterSession::new_in_epoch(48_000, ChannelLayout::stereo(), 73).unwrap();
    let mut oracle = MeasureEngine::new(48_000, ChannelLayout::stereo()).unwrap();
    let prefix = audio(12 * 48_000, 0, 0.01);
    assert!(session.push_active_at(&prefix, clock(0)));
    oracle.push(&prefix);
    let completed = session.time_raw_tail(1)[0].clone();
    let before = session.snapshot();
    // Peak only in the processed 90 ms tail, with no next complete TIME/legacy current point.
    let tail = audio(4_320, 12 * 48_000, 0.8);
    assert!(session.push_active_at(&tail, clock(12 * 48_000)));
    oracle.push(&tail);
    assert_eq!(
        session.time_raw_tail(1)[0].wire.values,
        completed.wire.values
    );
    assert_eq!(session.time_raw_tail(1)[0].completed, completed.completed);
    session.pause();
    let stopped = session.snapshot();
    let expected = oracle.finalize();
    assert_eq!(stopped.observed_frames, before.active_frames + 4_320);
    assert_eq!(session.observed_frames, before.observed_frames); // separate TIME cadence
    assert_eq!(stopped.active_frames, before.active_frames + 4_320);
    assert_eq!(stopped.current.true_peak, before.current.true_peak);
    assert!(stopped.summary.max_true_peak.unwrap() > before.summary.max_true_peak.unwrap() + 30.0);
    near(stopped.summary.lufs_i, expected.lufs_i);
    near(stopped.summary.lra, expected.lra);
    near(stopped.summary.max_true_peak, expected.max_true_peak);
    near(stopped.maximum.true_peak, expected.max_true_peak);
    near(stopped.max_lufs_m, before.max_lufs_m);
    near(stopped.maximum.lufs_m, before.maximum.lufs_m);
    assert!(oracle.max_lufs_m().unwrap() > stopped.max_lufs_m.unwrap());
    near(
        stopped.plr,
        expected
            .max_true_peak
            .zip(expected.lufs_i)
            .map(|(p, i)| p - i),
    );
    assert!(
        session.time_raw_tail(1).is_empty(),
        "Stop retires V2 current facts"
    );
    let resumed = audio(480, 12 * 48_000 + 4_320, 0.01);
    session.push_active_at(&resumed, clock(12 * 48_000 + 4_320));
    oracle.push(&resumed);
    near(
        session.snapshot().summary.max_true_peak,
        oracle.finalize().max_true_peak,
    );
    session.reset();
    assert!(session.snapshot().summary.max_true_peak.is_none());
}

#[test]
fn session_i_lra_and_peak_match_scalar_engine_for_small_pushes_and_moving_gates() {
    let mut session = MeterSession::new(48_000, ChannelLayout::stereo()).unwrap();
    let mut oracle = MeasureEngine::new(48_000, ChannelLayout::stereo()).unwrap();
    for slot in 0..321 {
        let gain = [0.0001, 0.003, 0.2, 0.7, 0.0][slot / 13 % 5];
        let samples = audio(4_800, slot * 4_800, gain);
        for chunk in samples.chunks(64) {
            assert!(session.push_active(chunk));
            oracle.push(chunk);
        }
        let expected = oracle.finalize();
        let actual = session.snapshot();
        near(actual.summary.lufs_i, expected.lufs_i);
        near(actual.summary.lra, expected.lra);
        near(actual.summary.max_true_peak, expected.max_true_peak);
    }
    let before = session.snapshot();
    assert!(!session.push_active(&[f64::NAN; 64]));
    assert!(!session.push_active(&[0.1; 63]));
    assert_eq!(session.snapshot().summary.lufs_i, before.summary.lufs_i);
    assert_eq!(session.snapshot().active_frames, before.active_frames);
}

fn rate_tone(rate: u32, start: usize, frames: usize, gain: f64) -> Vec<f64> {
    (start..start + frames)
        .flat_map(|frame| {
            let left =
                gain * (std::f64::consts::TAU * 997.0 * frame as f64 / f64::from(rate)).sin();
            [left, left * 0.71]
        })
        .collect()
}

fn finite_delta(pre: Option<f64>, post: Option<f64>, db: f64, tolerance: f64, context: &str) {
    let delta = post.zip(pre).map(|(b, a)| b - a);
    assert!(
        delta.is_some_and(|value| value.is_finite() && (value - db).abs() <= tolerance),
        "{context}: POST - PRE {delta:?}, expected {db} ±{tolerance}"
    );
}

#[test]
fn same_window_meter_sessions_record_zero_or_known_attenuation_at_supported_rates() {
    for rate in [44_100, 48_000, 96_000] {
        for db in [0.0_f64, -6.0] {
            let mut pre = MeterSession::new(rate, ChannelLayout::stereo()).unwrap();
            let mut post = MeterSession::new(rate, ChannelLayout::stereo()).unwrap();
            let amp = 10.0_f64.powf(db / 20.0);
            let block = rate as usize / 10;
            for step in 0..80 {
                let input = rate_tone(rate, step * block, block, 0.15);
                let output = input.iter().map(|value| value * amp).collect::<Vec<_>>();
                assert!(pre.push_active_at(&input, clock((step * block) as i64)));
                assert!(post.push_active_at(&output, clock((step * block) as i64)));
            }

            let (a, b) = (pre.snapshot(), post.snapshot());
            assert_eq!(a.observed_frames, u64::from(rate) * 8);
            assert_eq!(a.observed_frames, b.observed_frames);
            for (metric, left, right) in [
                ("M (LU)", a.current.lufs_m, b.current.lufs_m),
                ("S (LU)", a.current.lufs_s, b.current.lufs_s),
                ("I (LU)", a.summary.lufs_i, b.summary.lufs_i),
                (
                    "Max TP (dB)",
                    a.summary.max_true_peak,
                    b.summary.max_true_peak,
                ),
            ] {
                finite_delta(left, right, db, 0.02, &format!("{rate} Hz, {metric}"));
            }
            finite_delta(
                a.summary.lra,
                b.summary.lra,
                0.0,
                0.2,
                &format!("{rate} Hz, LRA (LU)"),
            );
        }
    }
}

#[test]
fn silence_reset_and_separated_i_gates_do_not_emit_a_false_zero_loudness() {
    let rate = 48_000;
    let block = rate as usize / 10;
    let mut session = MeterSession::new(rate, ChannelLayout::stereo()).unwrap();

    let push = |session: &mut MeterSession, start: usize, count: usize, gain: f64| {
        for step in start..start + count {
            let input = rate_tone(rate, step * block, block, gain);
            assert!(session.push_active_at(&input, clock((step * block) as i64)));
        }
    };

    push(&mut session, 0, 60, 0.0);
    let silence = session.snapshot();
    assert!(silence.current.lufs_m.is_none() && silence.current.lufs_s.is_none());
    assert!(silence.summary.lufs_i.is_none());
    assert!(silence.summary.max_true_peak.is_none());

    session.reset();
    push(&mut session, 0, 60, 0.000_001); // Below the absolute I gate; not digital silence.
    assert!(session.snapshot().summary.lufs_i.is_none());

    session.reset();
    push(&mut session, 0, 60, 0.0015);
    assert!(session.snapshot().summary.lufs_i.is_some()); // Above absolute gate in isolation.
    session.reset();
    push(&mut session, 0, 60, 0.15);
    let loud_i = session.snapshot().summary.lufs_i;
    push(&mut session, 60, 60, 0.0015); // Far below the relative gate after the loud passage.
    finite_delta(
        loud_i,
        session.snapshot().summary.lufs_i,
        0.0,
        0.25,
        "relative I gate (LU), including three transition blocks",
    );

    session.reset();
    assert!(session.snapshot().summary.lufs_i.is_none());
}

#[test]
fn n445_fixed_rate_and_callback_grid_keeps_pair_metric_and_duration() {
    for rate in [44_100, 48_000, 88_200, 96_000, 176_400, 192_000] {
        for block in [32usize, 64, 128, 256, 512, 1024, 2048, 4096] {
            let mut pre = MeterSession::new(rate, ChannelLayout::stereo()).unwrap();
            let mut post = MeterSession::new(rate, ChannelLayout::stereo()).unwrap();
            let frames = rate as usize * 4;
            for offset in (0..frames).step_by(block) {
                let input = rate_tone(rate, offset, block.min(frames - offset), 0.15);
                let output = input
                    .iter()
                    .map(|value| value * 10.0_f64.powf(-6.0 / 20.0))
                    .collect::<Vec<_>>();
                assert!(pre.push_active_at(&input, clock(offset as i64)));
                assert!(post.push_active_at(&output, clock(offset as i64)));
            }
            let (a, b) = (pre.snapshot(), post.snapshot());
            assert_eq!(a.observed_frames, frames as u64);
            assert_eq!(a.observed_frames, b.observed_frames);
            let geometry = format!("{rate} Hz {block} frames");
            finite_delta(a.current.lufs_m, b.current.lufs_m, -6.0, 0.02, &geometry);
            finite_delta(a.current.lufs_s, b.current.lufs_s, -6.0, 0.02, &geometry);
            finite_delta(a.summary.lufs_i, b.summary.lufs_i, -6.0, 0.02, &geometry);
            finite_delta(
                a.summary.max_true_peak,
                b.summary.max_true_peak,
                -6.0,
                0.02,
                &geometry,
            );
        }
    }
}
