use super::*;

const RATE: u32 = 48_000;

fn facts(at_ms: u64, run_ms: u64, returned: u64) -> PassFacts {
    PassFacts {
        at: at_ms * 1_000_000,
        run: run_ms * 48,
        heard: 1_000_000,
        returned,
    }
}

#[test]
fn a_loop_of_any_length_keeps_only_the_same_passage() {
    // Every lap length, every lag of PRE's publication, a host that renders PRE ahead.
    for lap_ms in [400_u64, 500, 960, 1_000, 1_951, 2_000, 8_000] {
        for ahead_ms in [0_u64, 5, 43, 200] {
            for position_ms in (100..=lap_ms).step_by(100) {
                for (pre_lap, post_lap) in [(4_u64, 4_u64), (3, 4), (2, 4), (4, 3), (5, 4)] {
                    let pre = 10_000 + pre_lap * lap_ms + position_ms;
                    let post = 10_000 + post_lap * lap_ms + position_ms + ahead_ms;
                    let returned = lap_ms * 48;
                    assert_eq!(
                        PassFacts::same_passage(
                            facts(pre, position_ms, returned),
                            facts(post, position_ms, returned),
                            RATE
                        ),
                        pre_lap == post_lap,
                        "lap {lap_ms} ahead {ahead_ms} at {position_ms}: {pre_lap}/{post_lap}"
                    );
                }
            }
        }
    }
}

#[test]
fn a_straight_run_proves_any_render_ahead() {
    // 1.5 s ahead, no return known: not yet at 1.6 s of playback, then always.
    let pair = |run| PassFacts::same_passage(facts(10_000, run, 0), facts(11_500, run, 0), RATE);
    assert!(!pair(1_600));
    assert!(pair(1_700));
    assert!(pair(60_000));
}

#[test]
fn a_seek_back_never_joins_what_was_heard_before_it() {
    // PRE's late point from before a return of 30 s, 700 ms earlier.
    assert!(PassFacts::same_passage(
        facts(10_000, 9_000, 0),
        facts(10_020, 9_000, 0),
        RATE
    ));
    assert!(!PassFacts::same_passage(
        facts(10_000, 9_000, 0),
        facts(11_020, 400, 30 * 48_000),
        RATE
    ));
}

#[test]
fn the_backlog_dates_a_span_before_now() {
    let at = HeardAt::before(5 * NS, 48_000, RATE).unwrap();
    assert_eq!(at.ns, 4 * NS);
    assert_eq!(at.after(24_000).unwrap().ns, 4 * NS + NS / 2);
    assert_eq!(HeardAt::before(5 * NS, 1, 0), None);
    assert_eq!(HeardAt::before(5, 48_000, RATE), None);
}

#[test]
fn a_reading_preempted_between_its_two_clocks_is_taken_again() {
    use std::cell::Cell;
    // 60 ms pass inside the first read; the second one is steady.
    let (calls, waiting) = (Cell::new(0_usize), || Some(4_800));
    let read = |times: &[u64]| {
        calls.set(0);
        let now = || {
            let at = times.get(calls.get()).copied();
            calls.set(calls.get() + 1);
            at
        };
        HeardAt::steady(now, waiting, RATE).map(|heard| heard.ns)
    };
    let ms = 1_000_000;
    assert_eq!(
        read(&[NS, NS + 60 * ms, NS + 61 * ms, NS + 62 * ms]),
        Some(NS + 62 * ms - 100 * ms)
    );
    let always: Vec<_> = (0..6).map(|n| NS + n * 60 * ms).collect();
    assert_eq!(read(&always), None);
    // The machine clock runs, forward only.
    let first = HeardAt::behind(|| Some(0), RATE).unwrap().ns;
    assert!(HeardAt::behind(|| Some(0), RATE).unwrap().ns >= first);
}

#[test]
fn an_unknown_lap_never_takes_a_short_loops_previous_pass() {
    // A side rebuilt at a wrap has heard nothing straight and knows no lap: 200 ms is a pass.
    assert!(!PassFacts::same_passage(
        facts(10_000, 0, 0),
        facts(10_200, 0, 0),
        RATE
    ));
    assert!(PassFacts::same_passage(
        facts(10_000, 0, 0),
        facts(10_043, 0, 0),
        RATE
    ));
}

#[test]
fn a_three_second_value_needs_the_same_three_seconds_on_both_sides() {
    let mut window = CommonWindow::default();
    let need = 144_000;
    let heard = |heard| PassFacts {
        heard,
        ..facts(0, 0, 0)
    };
    // POST reset at PRE's 480000: its own count starts again.
    for slot in 1..=40_u64 {
        let post = slot * 4_800;
        window.observe(480_000 + post, post, RATE);
        assert_eq!(
            window.covers(heard(480_000 + post), heard(post), post, need),
            post >= need,
            "slot {slot}"
        );
    }
    // A few samples of a wrap split differently keep it; PRE losing 100 ms does not.
    window.observe(480_000 + 196_801, 196_800, RATE);
    assert!(window.covers(heard(480_000), heard(196_800), 196_800, need));
    window.observe(480_000 + 201_600 - 4_800, 201_600, RATE);
    assert!(!window.covers(heard(480_000), heard(201_600), 201_600, need));
}
