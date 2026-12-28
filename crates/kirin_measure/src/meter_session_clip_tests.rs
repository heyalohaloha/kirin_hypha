//! LEVEL（Session の累積）と TIME の RUN（10 Hz の履歴の合計）は同じ CLIP の回数を言う。
//! 答えは素材の形で決まる：無音の中に ±1.0 の塊を置き、置いた数が答え。
use super::*;

const SR: u32 = 48_000;
const CELL: i64 = 4_800;

fn clock(position_samples: i64) -> MeterClockStart {
    MeterClockStart {
        position_samples: Some(position_samples),
        epoch: Some(1),
        source: crate::CaptureClockSource::ProjectTimeline,
        ..MeterClockStart::default()
    }
}

/// `from..to` の位置の音を、`clips`（位置と長さ）だけが頭打ちの音として 1024 frame ずつ渡す。
fn play(session: &mut MeterSession, from: i64, to: i64, clips: &[(i64, i64)]) {
    let mut at = from;
    while at < to {
        let frames = (to - at).min(1_024);
        let samples: Vec<f64> = (at..at + frames)
            .flat_map(|position| {
                let clipped = clips
                    .iter()
                    .any(|&(start, length)| position >= start && position < start + length);
                let value = if clipped { -1.0 } else { 0.0 };
                [value, value]
            })
            .collect();
        assert!(session.push_active_at(&samples, clock(at)));
        at += frames;
    }
}

fn level(session: &MeterSession) -> u64 {
    session.snapshot().stereo.clip_events[0]
}

/// RUN の画面が読む道（`time_history`）で、run ごとの合計。
fn runs(session: &MeterSession, resolution: MeterHistoryResolution) -> Vec<u64> {
    let mut output: Vec<(u64, u64)> = Vec::new();
    for row in session
        .time_history(resolution, 0, u64::MAX, 1_200)
        .unwrap()
    {
        let count = u64::from(row.clip_event_count[0]);
        match output.last_mut() {
            Some(last) if last.0 == row.run_id => last.1 += count,
            _ => output.push((row.run_id, count)),
        }
    }
    output.into_iter().map(|(_, count)| count).collect()
}

fn session() -> MeterSession {
    MeterSession::new(SR, ChannelLayout::stereo()).unwrap()
}

#[test]
fn run_counts_clips_in_the_partial_head_cell_and_across_cell_boundaries() {
    // 再生は格子の 1,100 frame（23 ms）手前から。最初の区切りは 100 ms に満たない。
    let start = 10 * CELL - 1_100;
    let clips = [
        (start + 10, 1),    // 最初の端数の区切り
        (start + 500, 3),   // 同上
        (10 * CELL - 1, 2), // 端数と次の区切りの境目をまたぐ 1 塊
        (12 * CELL - 1, 2), // 区切りの境目をまたぐ 1 塊
        (13 * CELL + 7, 1), // 途中
        (20 * CELL - 1, 1), // 最後の区切りの最後の標本
    ];
    let mut session = session();
    play(&mut session, start, 20 * CELL, &clips);
    session.pause();
    assert_eq!(level(&session), 6);
    assert_eq!(runs(&session, MeterHistoryResolution::Hz10), vec![6]);
    assert_eq!(runs(&session, MeterHistoryResolution::Hz1), vec![6]);
    // 端数の区切りは TIME の点にしない（点の数は完全な 100 ms の数）。
    assert_eq!(
        session
            .recent_history(MeterHistoryResolution::Hz10, 100)
            .len(),
        10
    );
}

#[test]
fn each_playback_keeps_its_own_clips_through_stop_loop_and_reset() {
    let mut session = session();
    play(
        &mut session,
        10 * CELL - 100,
        20 * CELL,
        &[(10 * CELL - 50, 1), (15 * CELL, 1)],
    );
    session.pause();
    // 同じ所へ戻して 2 回目（くり返し）。
    play(
        &mut session,
        10 * CELL - 2_000,
        20 * CELL,
        &[(10 * CELL - 1_500, 1), (10 * CELL - 700, 1), (11 * CELL, 1)],
    );
    assert_eq!(level(&session), 5);
    assert_eq!(runs(&session, MeterHistoryResolution::Hz10), vec![2, 3]);
    session.reset();
    play(
        &mut session,
        5 * CELL - 100,
        8 * CELL,
        &[(5 * CELL - 20, 1)],
    );
    assert_eq!(level(&session), 1);
    assert_eq!(runs(&session, MeterHistoryResolution::Hz10), vec![1]);
}

#[test]
fn a_reset_drops_clips_held_for_the_first_history_point() {
    let mut session = session();
    // 端数の区切りだけで RESET：持ち越し中の 1 回は次の session へ残らない。
    play(
        &mut session,
        5 * CELL - 100,
        5 * CELL + 480,
        &[(5 * CELL - 20, 1)],
    );
    session.reset();
    play(&mut session, 5 * CELL, 8 * CELL, &[]);
    assert_eq!(level(&session), 0);
    assert_eq!(runs(&session, MeterHistoryResolution::Hz10), vec![0]);
}

#[path = "meter_session_run_extras_tests.rs"]
mod run_extras;
