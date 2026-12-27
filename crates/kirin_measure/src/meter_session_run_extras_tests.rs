//! LEVEL の合計と RUN の行の合計（点の合計に足し分を足した物）は、停止と再開のどこでも同じ。
use super::*;
use crate::channel_layout::MAX_ABI_CHANNELS;

/// 画面が言う値：LEVEL の回数と、RUN の行ごと（run の番号、回数、最大 TP）。
fn shown(session: &MeterSession) -> (u64, Vec<(u64, u64, f64)>) {
    let snapshot = session.snapshot();
    let tail = snapshot.stop_tail;
    let mut rows: Vec<(u64, u64, f64)> = Vec::new();
    for row in session
        .time_history(MeterHistoryResolution::Hz10, 0, u64::MAX, 1_200)
        .unwrap()
    {
        let count = u64::from(row.clip_event_count[0]);
        let tp = row.true_peak.max.unwrap_or(f64::NEG_INFINITY);
        match rows.last_mut() {
            Some(last) if last.0 == row.run_id => {
                last.1 += count;
                last.2 = last.2.max(tp);
            }
            _ => rows.push((row.run_id, count, tp)),
        }
    }
    for row in &mut rows {
        for extra in tail.runs.iter().filter(|extra| extra.run_id == row.0) {
            row.1 += u64::from(extra.clip_events[0]);
            row.2 = row.2.max(extra.true_peak_dbtp.unwrap_or(f64::NEG_INFINITY));
        }
    }
    (
        snapshot.stereo.clip_events[0] + tail.level_clip_events[0],
        rows,
    )
}

fn counts(session: &MeterSession) -> (u64, Vec<u64>) {
    let (level, rows) = shown(session);
    (level, rows.into_iter().map(|row| row.1).collect())
}

#[test]
fn a_stopped_run_keeps_its_count_after_resume_and_the_next_stop() {
    // 端 2,000 frame は 10 ms の区切りの途中。端だけの区切りで観測する。
    let mut session = session();
    play(
        &mut session,
        10 * CELL,
        20 * CELL + 2_000,
        &[(15 * CELL, 1), (20 * CELL + 1_000, 3)],
    );
    session.pause();
    assert_eq!(counts(&session), (2, vec![2]), "stopped");
    let stopped_tp = shown(&session).1[0].2;
    assert!((stopped_tp - session.snapshot().summary.max_true_peak.unwrap()).abs() < 0.05);
    // 元の回数と点は変えない。
    assert_eq!(level(&session), 1);
    assert_eq!(runs(&session, MeterHistoryResolution::Hz10), vec![1]);
    session.pause();
    assert_eq!(counts(&session), (2, vec![2]), "stopped twice");

    // 再開の直後（まだ区切りが観測されていない）。
    play(&mut session, 20 * CELL + 2_000, 20 * CELL + 2_100, &[]);
    assert_eq!(counts(&session), (2, vec![2]), "just resumed");
    // 点が進んだ後。
    play(
        &mut session,
        20 * CELL + 2_100,
        24 * CELL,
        &[(22 * CELL, 1)],
    );
    assert_eq!(counts(&session), (3, vec![2, 1]), "after the next point");
    assert_eq!(shown(&session).1[0].2, stopped_tp);
    session.pause();
    assert_eq!(counts(&session), (3, vec![2, 1]), "stopped again");
}

#[test]
fn a_tail_that_shares_its_cell_with_the_next_playback_is_counted_once() {
    // 端 1,920 frame は 10 ms の区切りちょうど：次の再生の頭と同じ 100 ms に入る。
    let mut session = session();
    play(
        &mut session,
        10 * CELL,
        20 * CELL + 1_920,
        &[(20 * CELL + 1_000, 3)],
    );
    session.pause();
    assert_eq!(counts(&session), (1, vec![1]));
    play(
        &mut session,
        20 * CELL + 1_920,
        24 * CELL,
        &[(20 * CELL + 3_000, 1)],
    );
    let (level, rows) = counts(&session);
    assert_eq!((level, rows), (2, vec![1, 1]));
}

#[test]
fn stopping_again_before_anything_is_observed_counts_each_clip_once() {
    let mut session = session();
    play(
        &mut session,
        10 * CELL,
        20 * CELL + 1_920,
        &[(20 * CELL + 1_000, 3)],
    );
    session.pause();
    play(
        &mut session,
        20 * CELL + 1_920,
        20 * CELL + 2_400,
        &[(20 * CELL + 2_000, 1)],
    );
    session.pause();
    let tail = session.snapshot().stop_tail;
    assert_eq!(tail.level_clip_events[0], 2);
    assert_eq!(
        tail.runs.iter().map(|e| e.clip_events[0]).sum::<u32>(),
        2,
        "{tail:?}"
    );
}

#[test]
fn a_playback_cut_by_a_locate_keeps_its_partial_cell() {
    let mut session = session();
    play(
        &mut session,
        10 * CELL,
        15 * CELL + 1_000,
        &[(15 * CELL + 500, 1)],
    );
    // 止めずに別の位置へ：端数の区切りは点にならない。
    play(&mut session, 30 * CELL, 34 * CELL, &[(31 * CELL, 1)]);
    session.pause();
    assert_eq!(counts(&session), (2, vec![1, 1]));
}

#[test]
fn reset_and_a_new_layout_start_with_no_extras() {
    let mut first = session();
    play(&mut first, 10 * CELL, 20 * CELL + 2_000, &[(20 * CELL, 1)]);
    first.pause();
    assert_ne!(first.snapshot().stop_tail, StopTail::default());
    first.reset();
    assert_eq!(first.snapshot().stop_tail, StopTail::default());
    play(&mut first, 10 * CELL, 20 * CELL, &[]);
    first.pause();
    assert_eq!(counts(&first), (0, vec![0]));
    // 形式の切り替えは別の測定を作る。
    let other = MeterSession::new(SR, ChannelLayout::mono()).unwrap();
    assert_eq!(other.snapshot().stop_tail, StopTail::default());
}

#[test]
fn a_gap_after_stop_takes_the_dropped_tail_out_of_both() {
    let mut session = session();
    play(
        &mut session,
        10 * CELL,
        20 * CELL + 2_000,
        &[(15 * CELL, 1), (20 * CELL + 1_000, 3)],
    );
    session.pause();
    session.cut_missing_input();
    assert_eq!(counts(&session), (1, vec![1]));
}

#[test]
fn only_the_newest_runs_keep_extras() {
    let mut session = session();
    for index in 0..METER_RUN_EXTRA_CAPACITY as i64 + 2 {
        let start = (10 + index * 10) * CELL;
        play(
            &mut session,
            start,
            start + 2 * CELL + 2_000,
            &[(start + 2 * CELL + 1_000, 1)],
        );
        session.pause();
    }
    let ids: Vec<u64> = session
        .snapshot()
        .stop_tail
        .runs
        .iter()
        .map(|e| e.run_id)
        .collect();
    let rows = shown(&session).1;
    let newest: Vec<u64> = rows[2..].iter().map(|row| row.0).collect();
    assert_eq!(ids, newest);
    assert_eq!(
        rows.iter().map(|row| row.1).collect::<Vec<_>>(),
        vec![0, 0, 1, 1, 1, 1, 1, 1]
    );
}

#[test]
fn an_empty_tail_adds_nothing_at_stop() {
    let mut session = session();
    play(&mut session, 10 * CELL, 20 * CELL, &[(15 * CELL, 1)]);
    session.pause();
    let tail = session.snapshot().stop_tail;
    assert_eq!(tail.level_clip_events, [0; MAX_ABI_CHANNELS]);
    assert!(tail.runs.iter().all(|e| *e == RunExtra::default()));
    assert_eq!(counts(&session), (1, vec![1]));
}
