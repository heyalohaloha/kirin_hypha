// ── B-132 (G-115-382 共通B): bounded seal wait ──────────────────────────────
use std::time::Duration;

/// seal が前進すれば wait は true を返す（measure が post-drain finalize 完了を通知）。
#[test]
fn b132_wait_for_seal_true_when_seal_advances() {
    let sm = RecordStateMachine::new();
    let start = sm.seal();
    sm.bump_seal(); // measure 側 drain 完了相当
    assert!(super::wait_for_seal(
        &sm,
        start,
        None,
        Duration::from_millis(200),
        Duration::from_millis(200)
    ));
}

/// seal が前進せず、進捗（record_trace_queue の伸び）も無ければ、wait は
/// **bounded** に false を返す（measure 死/stall）。
/// = deadlock 回帰防止: 待ちは必ず有限時間で抜ける（unbounded wait なら teardown deadlock）。
#[test]
fn b132_wait_for_seal_times_out_bounded_when_stalled() {
    let sm = RecordStateMachine::new();
    let start = sm.seal();
    let t0 = Instant::now();
    let sealed = super::wait_for_seal(
        &sm,
        start,
        None,
        Duration::from_millis(120),
        Duration::from_millis(120),
    );
    let elapsed = t0.elapsed();
    assert!(!sealed, "seal 不前進・進捗なし → false（timeout）");
    assert!(
        elapsed >= Duration::from_millis(120) && elapsed < Duration::from_millis(2000),
        "bounded: timeout 近傍で抜ける（elapsed={elapsed:?}）"
    );
}

/// 先行 session の seal を今回 session の barrier が誤検出しない（seal_at_start で識別）。
#[test]
fn b132_wait_for_seal_ignores_prior_session_seal() {
    let sm = RecordStateMachine::new();
    sm.bump_seal(); // 先行 session の seal
    let start = sm.seal(); // 今回 session 開始 snapshot（= 1）
                           // 今回 session はまだ drain していない → 前進なし → timeout false。
    assert!(!super::wait_for_seal(
        &sm,
        start,
        None,
        Duration::from_millis(60),
        Duration::from_millis(60)
    ));
    sm.bump_seal(); // 今回 session の drain 完了
    assert!(super::wait_for_seal(
        &sm,
        start,
        None,
        Duration::from_millis(200),
        Duration::from_millis(200)
    ));
}

/// P3 (2026-07-10, offline bounce 構造修正) 回帰: `record_trace_queue` が伸び続けている
/// 間は、無進捗タイマーが都度リセットされるため、固定の短い timeout を大幅に超えても
/// 待ち続ける（offline bounce の大きな backlog を tight-drain する正当な処理時間を、
/// 固定 wall-clock 上限と誤って競合させない）。これが無いと、進捗中の drain でも
/// `no_progress_timeout` 相当の固定値だけで打ち切られ、完全なデータなのに
/// `drain_seal_timeout` になる（2026-07-10 実障害の一つ: 2Mix PRE が 152/152 frames
/// 揃っているのに `drain_seal_timeout` で failed）。
#[test]
fn b132_wait_for_seal_extends_while_trace_queue_keeps_growing() {
    let sm = Arc::new(RecordStateMachine::new());
    let start = sm.seal();
    let queue = new_record_trace_queue();

    // 別スレッドで「Measure Thread の tight-drain」を模擬する: no_progress_timeout(1s)
    // より短い間隔で queue へ新しいフレームを push し続け、最後に seal を bump する。
    // 合計処理時間 (~1.5s) は no_progress_timeout(1s) を超えるが、各 push が
    // 無進捗タイマーをリセットするので wait は timeout せずに済む。
    let sm_writer = Arc::clone(&sm);
    let queue_writer = Arc::clone(&queue);
    let handle = std::thread::spawn(move || {
        for i in 0..4u64 {
            std::thread::sleep(Duration::from_millis(300));
            queue_writer
                .lock()
                .unwrap()
                .push_back(RecordTraceSample::measured(
                    1,
                    i * 100,
                    0,
                    None,
                    MeasureResult::default(),
                    false,
                ));
        }
        std::thread::sleep(Duration::from_millis(300));
        sm_writer.bump_seal();
    });

    let sealed = super::wait_for_seal(
        &sm,
        start,
        Some(&queue),
        Duration::from_secs(1),
        Duration::from_secs(5),
    );
    handle.join().unwrap();

    assert!(
        sealed,
        "growing trace queue must keep extending the wait past a fixed 80ms ceiling"
    );
}

/// 進捗監視がある TRACE 経路では、queue が伸び続ける限り `absolute_timeout` では
/// 打ち切らない。固定の絶対上限を主決定要因にすると、長い offline bounce の正当な
/// drain まで `.failed` に落ち得るため。
#[test]
fn b132_wait_for_seal_does_not_apply_absolute_timeout_while_trace_queue_progresses() {
    let sm = Arc::new(RecordStateMachine::new());
    let start = sm.seal();
    let queue = new_record_trace_queue();

    let sm_writer = Arc::clone(&sm);
    let queue_writer = Arc::clone(&queue);
    let handle = std::thread::spawn(move || {
        for i in 0..3u64 {
            std::thread::sleep(Duration::from_millis(250));
            queue_writer
                .lock()
                .unwrap()
                .push_back(RecordTraceSample::measured(
                    1,
                    i * 100,
                    0,
                    None,
                    MeasureResult::default(),
                    false,
                ));
        }
        std::thread::sleep(Duration::from_millis(250));
        sm_writer.bump_seal();
    });

    let t0 = Instant::now();
    let sealed = super::wait_for_seal(
        &sm,
        start,
        Some(&queue),
        Duration::from_secs(1),
        Duration::from_millis(90),
    );
    let elapsed = t0.elapsed();
    handle.join().unwrap();

    assert!(sealed, "progressing drain must wait for the seal");
    assert!(
        elapsed >= Duration::from_millis(160),
        "test must run past the 90ms absolute timeout (elapsed={elapsed:?})"
    );
}
