//! LOOP と計測リセットの組み合わせで、違う周の PRE と POST を引かない事と、正しい差が必ず戻る事。
//! 点は、どの周の音かを自分で持つ（`PassFacts`）。
use super::super::*;
use super::*;
use crate::meter_history::MeterHistory;
use crate::meter_session::{TimeAuxiliaryClock, TimeRawPoint, TimeSourceSpan, TimeWirePoint};
use crate::pass_facts::{PassFacts, PassPoint};
use crate::{AuxiliaryClockSource, MeterHistoryRange};

const RATE: i64 = 48_000;
const STEP: i64 = 4_800;
/// POST の 1 点は、同じ周の PRE の 1 点より 5 ms 後に測り終える。
const POST_LATER_NS: u64 = 5_000_000;

/// 再生の始めから数えた k 番目（1 始まり）の 100 ms の点。`lap` はループの周。
#[derive(Clone, Copy)]
struct At {
    lap: i64,
    position: i64,
    /// その側の測定が数えた位置。
    observed: i64,
    /// 再生の始めからの sample 数（時刻の元）。
    global: i64,
    /// 途切れずに測った長さ。折り返しでは切れない。
    proven: i64,
    /// この周に入ってからの長さと、この周の始めで戻った長さ（0 は戻っていない）。
    run: i64,
    returned: i64,
    level: f64,
}

impl At {
    fn looping(k: i64, length: i64) -> Self {
        let global = k * STEP;
        let lap = (global - 1) / length;
        Self {
            lap,
            position: global - lap * length,
            observed: global,
            global,
            proven: global,
            run: global - lap * length,
            returned: if lap > 0 { length } else { 0 },
            level: -10.0 * lap as f64,
        }
    }

    /// `k` の時点で計測をリセットした側：観測位置と証明の長さは 0 から。
    fn after_reset(mut self, reset: i64) -> Self {
        self.observed = self.global - reset * STEP;
        self.proven = self.observed;
        self
    }

    fn pass(self, later: u64) -> PassFacts {
        // 周の始めからの位置。シークで戻った試験も、戻った後の run の長さは位置の差と同じ。
        let run = self.run.min(self.proven);
        PassFacts {
            at: 1_000_000_000 + (self.global as u64) * 1_000_000_000 / RATE as u64 + later,
            run: run as u64,
            heard: self.proven as u64,
            returned: self.returned as u64,
        }
    }
}

/// 連続の時計。`None` は時計の無い host。値は原点のずれ。
type Clock = Option<i64>;

fn time_point(at: At, length: i64, clock: Clock, later: u64, generation: u64) -> TimeWirePoint {
    let run_start = at.lap * length;
    TimeWirePoint {
        span: TimeSourceSpan {
            epoch: 1,
            incarnation: 1,
            generation,
            token: 1,
            sample_rate: RATE as u32,
            channels: 2,
        },
        run: at.lap as u64 + 1,
        observed: at.observed as u64,
        endpoint: Some(at.position),
        clock: CaptureClockSource::ProjectTimeline as u8,
        usable: true,
        auxiliary: clock.and_then(|origin| {
            TimeAuxiliaryClock::new(AuxiliaryClockSource::AudioUnitRender, origin + at.global)
        }),
        continuous_frames: (at.global - run_start).min(at.observed) as u64,
        latency_known: true,
        clock_origin: None,
        playback_start: None,
        crest: None,
        timing: Default::default(),
        values: [
            Some(at.level),
            Some(at.level),
            Some(at.level),
            Some(at.level),
            Some(at.level),
            Some(0.5),
        ],
        pass: Some(at.pass(later)),
    }
}

/// PRE と POST の TIME の結合を 1 回ぶん流す道具。
struct Time {
    state: TimeComparisonState,
    history: MeterHistory,
    length: i64,
    post_clock: Clock,
    pre_clock: Clock,
}

impl Time {
    fn new(length: i64, pre_clock: Clock, post_clock: Clock) -> Self {
        Self {
            state: TimeComparisonState::default(),
            history: MeterHistory::default(),
            length,
            pre_clock,
            post_clock,
        }
    }

    /// 公開は直近 32 点。POST の世代はリセットの後で 2。
    fn tick(&mut self, pre: &[At], post: &[At]) {
        let last32 = |points: &[At]| points[points.len().saturating_sub(32)..].to_vec();
        let publication = TimePublication {
            span: time_point(pre[0], self.length, self.pre_clock, 0, 1).span,
            points: last32(pre)
                .into_iter()
                .map(|at| time_point(at, self.length, self.pre_clock, 0, 1))
                .collect(),
        };
        let raw: Vec<_> = last32(post)
            .into_iter()
            .map(|at| TimeRawPoint {
                wire: time_point(at, self.length, self.post_clock, POST_LATER_NS, 2),
                completed: std::time::Instant::now(),
            })
            .collect();
        self.state
            .ingest(Some(&publication), &raw, &mut self.history);
    }

    fn current(&self, metric: usize) -> Option<f64> {
        self.state
            .point
            .as_ref()
            .and_then(|point| point.wire.values[metric])
    }

    fn history_values(&self) -> Vec<f64> {
        self.history
            .recent(MeterHistoryResolution::Hz10, 1_000)
            .iter()
            .filter_map(|row| row.lufs_m.mean)
            .collect()
    }

    /// 違う周を引いた値は、周ごとに 10 LU 違うので 0 にならない。
    fn assert_no_wrong_value(&self, context: &str) {
        for metric in 0..4 {
            let now = self.current(metric);
            assert!(
                now.is_none_or(|v| v == 0.0),
                "{context}: metric {metric} {now:?}"
            );
        }
        let history = self.history_values();
        assert!(
            history.iter().all(|v| *v == 0.0),
            "{context}: history {history:?}"
        );
    }
}

fn wire(at: At, later: u64) -> WirePoint {
    WirePoint {
        generation: 1,
        run_id: at.lap as u64 + 1,
        observed_frames: at.observed as u64,
        endpoint_samples: at.position,
        source: CaptureClockSource::ProjectTimeline as u8,
        lufs_m: Some(at.level),
        lufs_s: Some(at.level),
        true_peak: Some(at.level),
        correlation: Some(0.5),
        psr: Some(at.level),
        pass: Some(at.pass(later)),
    }
}

fn entry(at: At) -> MeterHistoryEntry {
    let exact = |value| MeterHistoryRange {
        min: Some(value),
        max: Some(value),
        mean: Some(value),
    };
    MeterHistoryEntry {
        resolution: MeterHistoryResolution::Hz10,
        measurement_epoch: 1,
        generation: 2,
        run_id: at.lap as u64 + 1,
        observation_count: 1,
        segment_id: 1,
        connects_previous: false,
        valid_count: [1; 5],
        first_observed_frames: at.observed as u64,
        last_observed_frames: at.observed as u64,
        first_timeline_endpoint_samples: Some(at.position),
        last_timeline_endpoint_samples: Some(at.position),
        timeline_source: CaptureClockSource::ProjectTimeline,
        clip_event_count: [0; crate::meter_history::METER_HISTORY_CHANNELS],
        lufs_m: exact(at.level),
        lufs_s: exact(at.level),
        true_peak: exact(at.level),
        correlation: exact(0.5),
        psr: exact(at.level),
    }
}

fn level_state() -> DeltaHistoryState {
    let mut delta = DeltaHistoryState::default();
    delta.bind(PairKey {
        instance_id: "pre".into(),
        instance_dir: "/tmp/pre".into(),
        owner_id: "owner".into(),
        daw_session_id: "song".into(),
        post_binding: None,
    });
    delta
}

fn level_tick(delta: &mut DeltaHistoryState, pre: &[At], post: &[At]) {
    let pre: Vec<_> = pre[pre.len().saturating_sub(32)..]
        .iter()
        .map(|&at| wire(at, 0))
        .collect();
    let passes: Vec<_> = post
        .iter()
        .map(|at| PassPoint {
            observed: at.observed as u64,
            facts: at.pass(POST_LATER_NS),
        })
        .collect();
    let post: Vec<_> = post.iter().map(|&at| entry(at)).collect();
    delta.join(&pre, &post, &passes, RATE as u32);
}

fn level_rows(delta: &DeltaHistoryState) -> Vec<MeterHistoryEntry> {
    delta.history.recent(MeterHistoryResolution::Hz10, 1_000)
}

fn level_values(delta: &DeltaHistoryState) -> Vec<f64> {
    level_rows(delta)
        .iter()
        .filter_map(|row| row.lufs_m.mean)
        .collect()
}

/// 1〜`last` の点。
fn points(last: i64, length: i64) -> Vec<At> {
    (1..=last).map(|k| At::looping(k, length)).collect()
}

/// `reset` より後の POST の点。
fn post_after(reset: i64, last: i64, length: i64) -> Vec<At> {
    (reset + 1..=last)
        .map(|k| At::looping(k, length).after_reset(reset))
        .collect()
}

#[test]
fn a_late_pre_point_of_the_previous_lap_stays_out_of_level_history() {
    // 2 秒ループ、5 周目の先頭で POST だけリセット。PRE の公開は 43200 まで。
    const L: i64 = 96_000;
    let reset = 80;
    let mut delta = level_state();
    level_tick(
        &mut delta,
        &points(reset + 9, L),
        &post_after(reset, reset + 10, L),
    );
    assert_eq!(level_values(&delta), vec![0.0; 6]);
    level_tick(
        &mut delta,
        &points(reset + 10, L),
        &post_after(reset, reset + 10, L),
    );
    assert_eq!(level_values(&delta), vec![0.0; 7]);
}

#[test]
fn a_one_second_loop_joins_again_after_the_post_is_reinserted() {
    const L: i64 = 48_000;
    let mut delta = level_state();
    level_tick(&mut delta, &points(50, L), &post_after(42, 50, L));
    assert_eq!(level_values(&delta), vec![0.0; 5]);
}

#[test]
fn a_one_second_loop_never_shows_the_previous_lap_as_the_current_value() {
    const L: i64 = 48_000;
    // 5 周目の先頭でリセット。POST は 5 周目の 0.4 秒、PRE の公開は 0.6 秒遅れ。
    let reset = 40;
    let mut time = Time::new(L, Some(0), Some(0));
    time.tick(&points(38, L), &post_after(reset, 44, L));
    time.assert_no_wrong_value("late publication");
    time.tick(&points(44, L), &post_after(reset, 44, L));
    time.assert_no_wrong_value("caught up");
    assert_eq!(time.current(0), Some(0.0));
}

/// 毎 100 ms、PRE の公開を `late` 点遅らせて流し、誤った値が一度も出ない事と、差が出る事を見る。
fn run_loop_after_reset(length: i64, late: i64, clock: Clock) -> usize {
    let slots = length / STEP;
    let reset = 4 * slots;
    let mut time = Time::new(length, clock, clock);
    let mut shown = 0;
    for now in reset + 1..=reset + 4 * slots {
        time.tick(&points(now - late, length), &post_after(reset, now, length));
        time.assert_no_wrong_value(&format!("length {length} late {late} now {now}"));
        shown += usize::from(time.current(0).is_some());
    }
    shown
}

#[test]
fn without_a_continuous_clock_a_one_second_wait_never_admits_the_previous_lap() {
    assert!(run_loop_after_reset(96_000, 6, None) > 0);
}

#[test]
fn a_host_with_separate_clock_origins_never_locks_onto_a_seeked_old_point() {
    // 直線再生で 10 秒から 9 秒へシークし、POST だけリセット。時計の原点は -48000 違う。
    let at = |k: i64| {
        let global = k * STEP;
        let seeked = global > 480_000;
        At {
            lap: i64::from(seeked),
            position: if seeked { global - 48_000 } else { global },
            observed: global,
            global,
            proven: global,
            run: if seeked { global - 480_000 } else { global },
            returned: if seeked { 48_000 } else { 0 },
            level: if seeked { -12.0 } else { -24.0 },
        }
    };
    let pre = |last: i64| (1..=last).map(at).collect::<Vec<_>>();
    let post = |last: i64| {
        (101..=last)
            .map(|k| at(k).after_reset(100))
            .collect::<Vec<_>>()
    };
    let mut delta = level_state();
    for now in 101..=140 {
        level_tick(&mut delta, &pre(now - 6), &post(now));
        let values = level_values(&delta);
        assert!(values.iter().all(|v| *v == 0.0), "now {now}: {values:?}");
    }
    assert!(level_values(&delta).len() > 20);
}

#[test]
fn three_second_values_continue_across_loop_wraps() {
    for length in [48_000, 96_000, 93_659] {
        let mut time = Time::new(length, Some(0), Some(0));
        for now in 1..=120 {
            time.tick(&points(now, length), &points(now, length));
            time.assert_no_wrong_value(&format!("length {length} now {now}"));
            if now * STEP >= 3 * RATE {
                for metric in [1, 3] {
                    assert_eq!(
                        time.current(metric),
                        Some(0.0),
                        "length {length} now {now} metric {metric}"
                    );
                }
            }
        }
    }
}

#[test]
fn level_history_leaves_three_second_values_empty_until_both_windows_are_full() {
    // 一定の音。10 秒の後に POST だけリセット。リセット後 3 秒までの POST の S はゼロを含む。
    const L: i64 = 960_000;
    let reset = 100;
    let post = |last: i64| {
        post_after(reset, last, L)
            .into_iter()
            .map(|mut at| {
                at.level = if at.proven < 3 * RATE { -16.77 } else { -12.0 };
                at
            })
            .collect::<Vec<_>>()
    };
    let flat = |last: i64| {
        let mut pre = points(last, L);
        pre.iter_mut().for_each(|at| at.level = -12.0);
        pre
    };
    let mut delta = level_state();
    for last in reset + 1..=reset + 40 {
        level_tick(&mut delta, &flat(last), &post(last));
    }
    let rows = level_rows(&delta);
    assert!(!rows.is_empty());
    for row in &rows {
        let full = row.last_observed_frames >= 3 * RATE as u64;
        assert_eq!(
            row.lufs_s.mean.is_some(),
            full,
            "observed {}",
            row.last_observed_frames
        );
        assert!(row.lufs_s.mean.is_none_or(|v| v == 0.0));
    }
}

#[test]
fn an_au_host_never_adopts_the_previous_lap_from_a_stalled_publication() {
    // 2 秒ループ。PRE の公開が 4 周目の終わりで止まり、POST は 5 周目の 57600 で初めて照合する。
    const L: i64 = 96_000;
    let reset = 80 + 11;
    let mut time = Time::new(L, Some(0), Some(0));
    for now in [92, 93, 94] {
        time.tick(&points(80, L), &post_after(reset, now, L));
        time.assert_no_wrong_value("stalled publication");
    }
    for now in 95..=110 {
        time.tick(&points(now, L), &post_after(reset, now, L));
        time.assert_no_wrong_value("publication resumed");
    }
    assert_eq!(time.current(0), Some(0.0));
}

#[test]
fn a_first_pair_across_a_wrap_does_not_block_correct_values_forever() {
    // PRE の公開は常に 4800 遅れる。リセット後の初回は POST 4800、PRE は前の周の 96000。
    const L: i64 = 96_000;
    assert!(run_loop_after_reset(L, 1, Some(0)) > 20);
}

/// 欄の無い古い PRE（None）とは、これまでと同じに位置で結ぶ。
#[test]
fn an_old_pre_without_the_moment_joins_by_position_as_before() {
    const L: i64 = 960_000;
    let mut delta = level_state();
    let pre: Vec<_> = points(10, L)
        .into_iter()
        .map(|at| WirePoint {
            pass: None,
            ..wire(at, 0)
        })
        .collect();
    let post: Vec<_> = points(10, L).into_iter().map(entry).collect();
    delta.ingest(&pre, &post, RATE as u32);
    assert_eq!(level_values(&delta), vec![0.0; 10]);
    assert!(level_rows(&delta)
        .iter()
        .all(|row| row.lufs_s.mean == Some(0.0)));
}
