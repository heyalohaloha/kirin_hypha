use super::*;

#[test]
fn stop_tail_is_settled_once_without_extending_time_history() {
    let mut session =
        MeterSession::new(48_000, crate::channel_layout::ChannelLayout::stereo()).unwrap();
    let mut record =
        MeasureEngine::new(48_000, crate::channel_layout::ChannelLayout::stereo()).unwrap();
    let prefix: Vec<_> = (0..48_000)
        .flat_map(|i| {
            let value = 0.01 * (std::f64::consts::TAU * 997.0 * i as f64 / 48_000.0).sin();
            [value, value]
        })
        .collect();
    session.push_active(&prefix);
    record.push(&prefix);
    let before = session.snapshot_v2();
    assert_eq!(before.processed_frames, 48_000);
    assert_eq!(before.pending_frames, 0);
    let tail = vec![0.8; 479 * 2];
    session.push_active(&tail);
    record.push(&tail);
    let active = session.snapshot_v2();
    assert_eq!(active.summary_status, MeterSessionSummaryStatus::Complete);
    assert_eq!(active.processed_frames, 48_000);
    assert_eq!(active.pending_frames, 479);
    assert_eq!(
        active.session.summary.max_true_peak,
        before.session.summary.max_true_peak
    );
    assert_eq!(
        record.finalize().max_true_peak,
        before.session.summary.max_true_peak
    );
    session.pause(); // Stop and bypass use the same non-RT Session pause path.
    let stopped = session.snapshot_v2();
    assert_eq!(stopped.session.state, MeterSessionState::Paused);
    assert_eq!(stopped.summary_status, MeterSessionSummaryStatus::Complete);
    assert_eq!(
        (stopped.processed_frames, stopped.pending_frames),
        (48_479, 0)
    );
    assert_eq!(stopped.session.observed_frames, 48_479);
    assert_eq!(session.observed_frames, 48_000);
    assert!(!stopped.pending_loudness_gates_unchanged);
    assert!(!active.pending_loudness_gates_unchanged);

    // Positive distinct peak proof: 479 real, high frames, no synthetic PCM.
    assert!(stopped.stopped_max_tp.unwrap() > before.session.summary.max_true_peak.unwrap() + 30.0);
    assert!(
        stopped.session.summary.max_true_peak.unwrap()
            > before.session.summary.max_true_peak.unwrap() + 30.0
    );
    assert!(session.time_raw_tail(1).is_empty());
    assert_eq!(stopped.session.generation, before.session.generation);
    session.push_active(&[0.8; 2]);
    record.push(&[0.8; 2]);
    let resumed = session.snapshot_v2();
    assert_eq!(resumed.summary_status, MeterSessionSummaryStatus::Complete);
    assert_eq!(resumed.processed_frames, 48_480);
    assert_eq!(resumed.pending_frames, 0);
    assert!(resumed.stopped_max_tp.is_none());
    assert!(!resumed.pending_loudness_gates_unchanged);
    assert!(
        resumed.session.summary.max_true_peak.unwrap()
            > before.session.summary.max_true_peak.unwrap() + 30.0
    );
    assert_eq!(
        resumed.session.summary.max_true_peak,
        record.finalize().max_true_peak
    );
    assert_eq!(
        resumed.session.current.true_peak,
        before.session.current.true_peak
    );
    assert_eq!(resumed.session.max_lufs_m, before.session.max_lufs_m);
    session.reset();
    let reset = session.snapshot_v2();
    assert_eq!(reset.summary_status, MeterSessionSummaryStatus::Empty);
    assert_eq!((reset.processed_frames, reset.pending_frames), (0, 0));
    assert_ne!(reset.session.generation, before.session.generation);
}

#[test]
fn exact_eof_drain_preserves_path2_frame_counts_without_publishing_a_time_cell() {
    for (frames, last, previous_observed, previous_processed) in [
        (1_343_998_usize, 478_u64, 1_339_200_u64, 1_343_520_u64),
        (153_604, 4, 153_600, 153_600),
    ] {
        let mut session = MeterSession::new(48_000, ChannelLayout::stereo()).unwrap();
        let mut remaining = frames;
        while remaining > 0 {
            let real_count = remaining.min(480);
            assert!(session.push_active(&vec![0.04; real_count * 2]));
            remaining -= real_count;
        }
        // Detached prototype only: worker retirement takes no native Stop receipt.
        session.retire_time_worker_span();
        let prefix = session.snapshot_v2();
        let history = session.history_publication_revision();
        assert_eq!(
            (
                prefix.session.observed_frames,
                prefix.processed_frames,
                prefix.pending_frames
            ),
            (previous_observed, previous_processed, last)
        );
        assert!(!session.seal_exact_offline_tail(
            prefix.session.generation.wrapping_add(1),
            prefix.session.measurement_epoch,
            frames as u64
        ));
        assert!(!session.seal_exact_offline_tail(
            prefix.session.generation,
            prefix.session.measurement_epoch,
            frames as u64 + 1
        ));
        assert_eq!(session.snapshot_v2().pending_frames, last);
        assert!(session.seal_exact_offline_tail(
            prefix.session.generation,
            prefix.session.measurement_epoch,
            frames as u64
        ));
        let sealed = session.snapshot_v2();
        assert_eq!(sealed.summary_status, MeterSessionSummaryStatus::Complete);
        assert_eq!(
            (
                sealed.session.active_frames,
                sealed.session.observed_frames,
                sealed.processed_frames,
                sealed.pending_frames
            ),
            (frames as u64, frames as u64, frames as u64, 0)
        );
        assert_eq!(history, session.history_publication_revision());
        assert!(session.seal_exact_offline_tail(
            prefix.session.generation,
            prefix.session.measurement_epoch,
            frames as u64
        ));
        assert_eq!(session.snapshot_v2().processed_frames, frames as u64);
    }
}

#[test]
fn partial_input_provenance_is_frame_exact_at_round_and_nonround_rates() {
    for rate in [44_117, 48_000] {
        let mut session =
            MeterSession::new(rate, crate::channel_layout::ChannelLayout::stereo()).unwrap();
        for frames in [1, 31, 479, 2, 433, 441, 123] {
            assert!(session.push_active(&vec![0.1; frames * 2]));
            let snapshot = session.snapshot_v2();
            assert_eq!(
                snapshot.processed_frames + snapshot.pending_frames,
                snapshot.session.active_frames
            );
            assert!(snapshot.pending_frames < u64::from(((rate + 5) / 10).div_ceil(10)));
            assert_eq!(snapshot.summary_status, MeterSessionSummaryStatus::Complete);
        }
        let before = session.snapshot_v2();
        assert!(!session.push_active(&[f64::NAN; 2]));
        let after = session.snapshot_v2();
        // 切れ目の前に受け付けた端数は、そこで 1 回だけ数え切る（N1822）。
        assert_eq!(
            (after.processed_frames, after.pending_frames),
            (before.processed_frames + before.pending_frames, 0)
        );
    }
}

#[test]
fn repeated_reset_rebases_session_coverage_without_rewinding_engine_clock() {
    let mut session =
        MeterSession::new(48_000, crate::channel_layout::ChannelLayout::stereo()).unwrap();
    session.push_active(&vec![0.1; 48_000 * 2]);
    let logical_before = session.engine.session_processed_frames();
    let generation = session.snapshot().generation;
    session.reset();
    assert_eq!(session.engine.session_processed_frames(), logical_before);
    assert_eq!(
        (
            session.snapshot_v2().processed_frames,
            session.snapshot_v2().pending_frames
        ),
        (0, 0)
    );
    session.push_active(&vec![0.2; 491 * 2]);
    let partial = session.snapshot_v2();
    assert_eq!(
        (
            partial.processed_frames,
            partial.pending_frames,
            partial.session.active_frames
        ),
        (480, 11, 491)
    );
    assert_eq!(partial.session.observed_frames, 0);
    session.push_active(&vec![0.2; (4_800 - 491) * 2]);
    let complete = session.snapshot_v2();
    assert_eq!(
        (
            complete.processed_frames,
            complete.pending_frames,
            complete.session.active_frames
        ),
        (4_800, 0, 4_800)
    );
    assert_eq!(complete.summary_status, MeterSessionSummaryStatus::Complete);
    assert_eq!(
        session.engine.session_processed_frames(),
        logical_before + 4_800
    );
    assert!(complete.session.current.lufs_m.is_some());
    assert_eq!(session.time_raw_tail(1).len(), 1);
    session.reset();
    let logical_second = session.engine.session_processed_frames();
    session.push_active(&vec![0.1; 31 * 2]);
    assert_eq!(session.snapshot_v2().pending_frames, 31);
    session.reset(); // Pending input is discarded; it does not enter the processed origin.
    assert_eq!(session.engine.session_processed_frames(), logical_second);
    session.push_active(&vec![0.1; 480 * 2]);
    let latest = session.snapshot_v2();
    assert_eq!(
        (
            latest.processed_frames,
            latest.pending_frames,
            latest.session.active_frames
        ),
        (480, 0, 480)
    );
    assert_eq!(latest.session.generation, generation + 3);
}

#[test]
fn stopped_loudness_gate_proof_never_crosses_needed_frames() {
    use ebur128::{EbuR128, Mode};
    for rate in [44_117_u32, 48_000] {
        let mut ebu = EbuR128::new(1, rate, Mode::I | Mode::LRA).unwrap();
        let first = (((rate + 5) / 10) * 4) as usize;
        assert!(ebu.pending_loudness_gates_unchanged(first - 1));
        assert!(!ebu.pending_loudness_gates_unchanged(first));
        ebu.add_frames_f64(&vec![0.1; first - 1]).unwrap();
        assert!(!ebu.pending_loudness_gates_unchanged(1));
        ebu.add_frames_f64(&[0.1]).unwrap();
        assert!(ebu.pending_loudness_gates_unchanged(1));
    }
}

#[test]
fn path2_same_signal_and_real_stop_tail_under_variable_native_partition() {
    const BLOCKS: [usize; 10] = [32, 441, 480, 64, 4096, 1024, 33, 2048, 512, 65];
    for rate in [44_100_u32, 48_000, 88_200, 96_000, 176_400, 192_000] {
        let layout = crate::channel_layout::ChannelLayout::stereo();
        let end = (rate as usize) * 4 + 29;
        let signal: Vec<f64> = (0..end)
            .flat_map(|i| {
                let x = 0.04 * (std::f64::consts::TAU * 997.0 * i as f64 / f64::from(rate)).sin();
                let z = if i + 20 > end { x + 0.45 } else { x };
                [z, z * 0.5]
            })
            .collect();
        let mut single = MeterSession::new(rate, layout).unwrap();
        let mut mixed = MeterSession::new(rate, layout).unwrap();
        // Use same source span; vary only rebuffering. Do not emulate missing callbacks.
        let feed = |s: &mut MeterSession, size: usize| {
            let mut at = 0;
            let mut step = 0;
            while at < end {
                let n = if size == 0 {
                    BLOCKS[step % BLOCKS.len()]
                } else {
                    size
                };
                let next = (at + n).min(end);
                assert!(s.push_active(&signal[at * 2..next * 2]));
                at = next;
                step += 1;
            }
            s.pause();
            s.snapshot_v2()
        };
        let a = feed(&mut single, 512);
        let b = feed(&mut mixed, 0);
        assert_eq!(a.processed_frames + a.pending_frames, end as u64);
        assert_eq!(b.processed_frames + b.pending_frames, end as u64);
        assert_eq!(a.processed_frames, b.processed_frames);
        assert_eq!(a.pending_frames, b.pending_frames);
        assert_eq!(
            a.pending_loudness_gates_unchanged,
            b.pending_loudness_gates_unchanged
        );
        assert_eq!(a.summary_status, b.summary_status);
        for (expected, actual) in [
            (a.session.summary.lufs_i, b.session.summary.lufs_i),
            (a.session.summary.lra, b.session.summary.lra),
            (a.stopped_max_tp, b.stopped_max_tp),
        ] {
            match (expected, actual) {
                (Some(x), Some(y)) => assert!(
                    (x - y).abs() <= 1e-8,
                    "different result at {rate} Hz: {x} vs {y}"
                ),
                (None, None) => {}
                _ => panic!("coverage mismatch at {rate} Hz"),
            }
        }
    }
}

#[test]
fn pause_resume_seek_settles_real_frames_once_without_padding_or_old_generation() {
    use crate::{CaptureClockSource, MeterClockStart};
    use ebur128::{EbuR128, Mode};
    let rate = 48_000;
    let layout = ChannelLayout::stereo();
    let mut session = MeterSession::new_in_epoch(rate, layout, 61).unwrap();
    let mode = Mode::I | Mode::LRA | Mode::TRUE_PEAK;
    let mut independent = EbuR128::new(2, rate, mode).unwrap();
    independent.set_channel_map(&layout.loudness_map()).unwrap();
    let generation = session.generation;
    let at = |position, epoch| MeterClockStart {
        position_samples: Some(position),
        epoch: Some(epoch),
        source: CaptureClockSource::ProjectTimeline,
        ..Default::default()
    };
    let mut total = 0;
    for (index, frames) in [192_004, 7, 478, 503, 215_019].into_iter().enumerate() {
        let waveform: Vec<_> = (0..frames)
            .flat_map(|n| {
                let level = if n + 3 >= frames {
                    0.87
                } else if index % 2 == 0 {
                    0.035
                } else {
                    0.31
                };
                let v =
                    level * (std::f64::consts::TAU * 997.0 * f64::from(n) / f64::from(rate)).cos();
                [v, v * 0.51]
            })
            .collect();
        independent.add_frames_f64(&waveform).unwrap();
        // A seek changes the TIME run independently of this user's Meter Session.
        let timeline = if index < 2 { total } else { 960_000 + total };
        assert!(session.push_active_at(&waveform, at(timeline, (index >= 2) as u64 + 1)));
        total += i64::from(frames);
        let seen = session.snapshot_v2();
        let time_frames = session.observed_frames;
        if seen.pending_frames > 0 {
            assert!(!session.engine.settle_session_pause(seen.pending_frames + 1));
            assert_eq!(
                session.snapshot_v2().processed_frames,
                seen.processed_frames
            );
        }
        session.pause();
        session.pause(); // Duplicate receipt is not another submission.
        let paused = session.snapshot_v2();
        assert_eq!(paused.session.generation, generation);
        assert_eq!(paused.session.measurement_epoch, 61);
        assert_eq!(
            (paused.processed_frames, paused.pending_frames),
            (total as u64, 0)
        );
        assert_eq!(paused.session.observed_frames, total as u64);
        assert_eq!(session.observed_frames, time_frames);
        assert!(session.time_raw_tail(1).is_empty()); // pause contributes no new TIME observation
        for (actual, expected) in [
            (
                paused.session.summary.lufs_i,
                independent.loudness_global().unwrap(),
            ),
            (
                paused.session.summary.lra,
                independent.loudness_range().unwrap(),
            ),
            (
                paused.stopped_max_tp,
                20.0 * independent.true_peak_at_cutoff().unwrap().log10(),
            ),
        ] {
            assert!(
                (actual.unwrap() - expected).abs() < 1e-7,
                "padding, lost or repeated EBU input: {actual:?} != {expected}"
            );
        }
    }
    session.reset();
    assert_eq!(
        session.snapshot_v2().summary_status,
        MeterSessionSummaryStatus::Empty
    );
    session.push_active_at(&[0.25, -0.25], at(0, 4));
    session.pause();
    let reset = session.snapshot_v2();
    assert_eq!(
        (
            reset.processed_frames,
            reset.pending_frames,
            reset.session.observed_frames
        ),
        (1, 0, 1)
    );
    assert_eq!(reset.session.generation, generation + 1);
    assert!(reset.session.summary.lufs_i.is_none());
    assert!(reset.stopped_max_tp.unwrap() < -10.0);
    let new_layout = MeterSession::new_in_epoch(rate, ChannelLayout::stereo(), 62).unwrap();
    assert_eq!(new_layout.snapshot_v2().processed_frames, 0);
    assert_eq!(new_layout.snapshot_v2().session.measurement_epoch, 62);
}

#[test]
fn n1762_session_rejects_gap_without_stale_current_and_preserves_completed_peak() {
    let mut s = MeterSession::new(48000, ChannelLayout::stereo()).unwrap();
    let tone: Vec<_> = (0..48000 * 4)
        .flat_map(|i| {
            let x = 0.5 * (std::f64::consts::TAU * 997. * i as f64 / 48000.).sin();
            [x, x]
        })
        .collect();
    assert!(s.push_active(&tone));
    let before = s.snapshot();
    assert!(before.current.lufs_m.is_some() && before.stereo.correlation.is_some());
    assert!(!s.push_active(&[f64::NAN, 0.5]));
    let gap = s.snapshot();
    assert_eq!(gap.active_frames, before.active_frames);
    assert_eq!(gap.summary.max_true_peak, before.summary.max_true_peak);
    assert!(gap.current.lufs_m.is_none() && gap.stereo.correlation.is_none());
    let quiet: Vec<_> = tone.iter().map(|x| x * 0.1).collect();
    for (i, slot) in quiet.chunks(9600).enumerate() {
        assert!(s.push_active(slot));
        let snapshot = s.snapshot();
        if i < 3 {
            assert!(snapshot.current.lufs_m.is_none());
        }
        if i < 29 {
            assert!(snapshot.current.lufs_s.is_none() && snapshot.stereo.correlation.is_none());
        }
    }
    assert!(s.snapshot().current.lufs_s.is_some());
    assert!(
        (s.snapshot().summary.max_true_peak.unwrap() - before.summary.max_true_peak.unwrap()).abs()
            < 0.1
    );
}
