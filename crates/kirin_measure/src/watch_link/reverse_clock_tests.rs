use super::*;

fn stamp(wall_ms: u64, mono_ms: u64) -> Clock {
    Clock { wall_ms, mono_ms }
}

#[test]
fn watch_reverse_clock_sleep_recovers_without_rearming_opt_in() {
    let mut state = Reverse::default();
    let first = stamp(10_000, 3_000);
    assert_eq!(state.observe_clock(Some(first)), None);
    assert_eq!(state.clock_floor, None);
    assert!(state.transition_opt_in(true, || Some(first)));
    assert_eq!(
        state.observe_clock(Some(stamp(3_610_000, 3_000))),
        None,
        "the first sample after a gap never carries a current action"
    );
    assert_eq!(state.resume_after_wall_ms, 3_610_000);
    assert_eq!(state.enabled_since, Some(first));
    assert_eq!(
        state.observe_clock(Some(stamp(3_610_001, 3_001))),
        Some(3_610_001)
    );
}

#[test]
fn watch_reverse_clock_keeps_the_prior_timestamp_boundary_on_backward_jump() {
    let mut state = Reverse::default();
    assert!(state.transition_opt_in(true, || Some(stamp(20_000, 3_000))));
    assert_eq!(state.observe_clock(Some(stamp(10_000, 3_100))), None);
    assert_eq!(state.resume_after_wall_ms, 20_100);
    assert_eq!(
        state.observe_clock(Some(stamp(10_101, 3_201))),
        Some(10_101)
    );
    assert_eq!(state.resume_after_wall_ms, 20_100);
    assert_eq!(
        state.observe_clock(Some(stamp(20_101, 13_201))),
        Some(20_101)
    );
    assert_eq!(state.resume_after_wall_ms, 20_100);
}

#[test]
fn watch_reverse_clock_small_skew_cannot_extend_expiry_and_unknown_reanchors() {
    let mut state = Reverse::default();
    assert!(state.transition_opt_in(true, || Some(stamp(10_000, 3_000))));
    assert_eq!(
        state.observe_clock(Some(stamp(10_110, 3_100))),
        Some(10_110)
    );
    assert_eq!(
        state.observe_clock(Some(stamp(10_190, 3_200))),
        Some(10_210)
    );
    assert_eq!(state.observe_clock(None), None);
    assert_eq!(state.resume_after_wall_ms, 10_210);
    assert_eq!(state.observe_clock(Some(stamp(10_212, 3_202))), None);
    assert_eq!(state.resume_after_wall_ms, 10_212);
    assert_eq!(
        state.observe_clock(Some(stamp(10_213, 3_203))),
        Some(10_213)
    );
}

#[test]
fn watch_reverse_clock_discontinuity_requires_a_new_sample_before_any_use() {
    for (initial, next, floor) in [
        (stamp(u64::MAX, 0), stamp(u64::MAX, 1), u64::MAX),
        (stamp(100, 2), stamp(101, 1), 101),
        (stamp(100, 2), stamp(1_102, 3), 1_102),
    ] {
        let mut state = Reverse::default();
        assert!(state.transition_opt_in(true, || Some(initial)));
        assert_eq!(state.observe_clock(Some(next)), None);
        assert_eq!(state.clock_floor, Some(next));
        assert_eq!(state.resume_after_wall_ms, floor);
        assert_eq!(state.enabled_since, Some(initial));
    }
}

#[test]
fn watch_editor_epoch_follows_selection_not_window_creation() {
    let mut state = Reverse::default();
    state.bind_window_at(1, 100, || Some(stamp(150, 50)));
    let initial = state.window.unwrap();
    state.bind_window_at(1, 100, || panic!("same selection is not a new epoch"));
    assert_eq!(state.window.unwrap().since, initial.since);
    state.bind_window_at(1, 0, || panic!("closing does not need a timestamp"));
    assert!(state.window.is_none());
    state.bind_window_at(2, 120, || Some(stamp(160, 60)));
    let next = state.window.unwrap();
    assert_eq!(next.opened, 120);
    assert_eq!(next.since, stamp(160, 60));
    assert!(next.generation > initial.generation);
    state.bind_window_at(1, 100, || None);
    assert!(state.window.is_none());
}
