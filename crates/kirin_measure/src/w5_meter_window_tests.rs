use super::*;

fn span(start: i64) -> W5ActiveSpan {
    W5ActiveSpan {
        identity: W5MeterIdentity {
            pre_owner: [12, 98],
            pre_run: 1,
            pre_pdc_generation: 0,
            post_pdc_generation: 0,
            selected_post: None,
            local_ring: 1,
            local_capture_epoch: 1,
            local_run: 1,
            local_clock_revision: 1,
            local_format_generation: 1,
            rate: 100,
            channels: 2,
        },
        project_start: start,
        pre_processing_start: start + 480,
    }
}

#[test]
fn w5_active_slices_recover_short_before_long() {
    let mut tracker = W5WindowTracker::new(100, 2);
    // A chunk closes twice and the third point straddles two pushes.
    tracker.accept_active(35, Some(span(0)));
    for end in [10, 20, 30] {
        assert!(tracker.close(10, Some(end)).short_400ms.is_none());
    }
    tracker.accept_active(265, Some(span(35)));
    let ready = tracker.close(270, Some(300));
    let short = ready.short_400ms.unwrap();
    assert_eq!((short.start.project_start, short.project_end), (260, 300));
    assert_eq!(
        (short.start.pre_processing_start, short.pre_processing_end),
        (740, 780)
    );
    assert_eq!(ready.long_3s.unwrap().start.project_start, 0);

    // A rejected frame cannot disappear from the engine's coverage accounting.
    tracker.accept_active(1, None);
    tracker.accept_active(39, Some(span(301)));
    assert!(tracker.close(40, Some(340)).short_400ms.is_none());
    tracker.accept_active(1, Some(span(340)));
    let first = tracker.close(1, Some(341));
    assert_eq!(first.short_400ms.unwrap().start.project_start, 301);
    assert!(first.long_3s.is_none());
    tracker.accept_active(260, Some(span(341)));
    let complete = tracker.close(260, Some(601));
    assert_eq!(complete.long_3s.unwrap().start.project_start, 301);
}

#[test]
fn w5_pending_frames_survive_retirement_only_as_unknown() {
    let mut tracker = W5WindowTracker::new(100, 2);
    tracker.accept_active(30, Some(span(0)));
    tracker.retire();
    tracker.accept_active(20, Some(span(90)));
    assert!(tracker.close(50, Some(110)).short_400ms.is_none());
    tracker.accept_active(20, Some(span(110)));
    assert_eq!(
        tracker
            .close(20, Some(130))
            .short_400ms
            .unwrap()
            .start
            .project_start,
        90
    );
    tracker.accept_active(300, Some(span(130)));
    assert!(tracker.close(300, Some(431)).short_400ms.is_none());
}

#[test]
fn w5_continuity_cannot_cross_capture_identity_even_with_identical_clock() {
    let mut tracker = W5WindowTracker::new(100, 2);
    let mut next = span(390);
    next.identity.local_capture_epoch = 2;
    tracker.accept_active(30, Some(span(360)));
    tracker.accept_active(30, Some(next));
    assert!(tracker.close(60, Some(420)).short_400ms.is_none());
    let mut tail = span(420);
    tail.identity.local_capture_epoch = 2;
    tracker.accept_active(10, Some(tail));
    let frame = tracker.close(10, Some(430)).short_400ms.unwrap();
    assert_eq!(frame.start.project_start, 390);
    assert_eq!(frame.start.identity.local_capture_epoch, 2);
}

#[test]
fn w5_ledger_overflow_leaves_unknown_frame_debt_not_zero() {
    let mut tracker = W5WindowTracker::new(100, 2);
    for i in 0..=MAX_PENDING_SPANS {
        // Distinct coordinates deliberately stop the queue from coalescing.
        tracker.accept_active(1, Some(span(i as i64 * 2)));
    }
    tracker.accept_active(40, Some(span(500)));
    assert!(tracker
        .close(MAX_PENDING_SPANS as u64 + 40, Some(539))
        .short_400ms
        .is_none());
    assert_eq!(
        tracker
            .close(1, Some(540))
            .short_400ms
            .unwrap()
            .start
            .project_start,
        500
    );
}

fn linear_post(position: i64, pre: u64, post: u64, local_run: u64) -> W5ActiveSpan {
    let mut p = span(position);
    p.identity.pre_pdc_generation = pre;
    p.identity.post_pdc_generation = post;
    p.identity.local_run = local_run;
    p.identity.selected_post = Some((
        W5Binding {
            host_incarnation: [1, 2],
            binding_revision: 6,
            pre_owner: p.identity.pre_owner,
            post_owner: [7, 8],
            claim: 1,
            rate: p.identity.rate,
            channels: p.identity.channels,
            pre_floor: 2,
        },
        1_u64 << 32,
    ));
    p
}

fn close_linear(
    tracker: &mut W5WindowTracker,
    start: i64,
    frames: u64,
    pre: u64,
    post: u64,
    run: u64,
) -> W5MeterWindows {
    tracker.accept_active(frames, Some(linear_post(start, pre, post, run)));
    tracker.close(frames, Some(start + frames as i64))
}

#[test]
fn w5_reaper_linear_seek_drops_window() {
    let mut tracker = W5WindowTracker::new(100, 2);
    assert!(close_linear(&mut tracker, 0, 300, 3, 9, 1)
        .long_3s
        .is_some());
    // The host can seek to the same numerical position; the new role run is decisive.
    assert!(close_linear(&mut tracker, 300, 39, 3, 9, 2)
        .short_400ms
        .is_none());
    let m = close_linear(&mut tracker, 339, 1, 3, 9, 2);
    assert_eq!(m.short_400ms.unwrap().start.project_start, 300);
    assert!(m.long_3s.is_none());
    assert!(close_linear(&mut tracker, 340, 259, 3, 9, 2)
        .long_3s
        .is_none());
    let s = close_linear(&mut tracker, 599, 1, 3, 9, 2);
    assert_eq!(s.long_3s.unwrap().start.identity.local_run, 2);
}

#[test]
fn w5_reaper_linear_pdc_change_drops_window() {
    let mut tracker = W5WindowTracker::new(100, 2);
    assert!(close_linear(&mut tracker, 0, 300, 3, 9, 1)
        .long_3s
        .is_some());
    // 480 -> 2400: one side's evidence may change first, while positions remain continuous.
    assert!(close_linear(&mut tracker, 300, 40, 4, 9, 1)
        .long_3s
        .is_none());
    assert!(close_linear(&mut tracker, 340, 39, 4, 10, 1)
        .short_400ms
        .is_none());
    assert!(close_linear(&mut tracker, 379, 1, 4, 10, 1)
        .short_400ms
        .is_some());
    // Raw PDC returns to 480, but its credential is new. An absent input counts as unknown PCM.
    tracker.accept_active(1, None);
    assert!(tracker.close(1, Some(381)).short_400ms.is_none());
    assert!(close_linear(&mut tracker, 381, 39, 5, 11, 1)
        .short_400ms
        .is_none());
    let new = close_linear(&mut tracker, 420, 1, 5, 11, 1);
    assert_eq!(
        new.short_400ms.unwrap().start.identity.post_pdc_generation,
        11
    );
    assert!(new.long_3s.is_none());
}

fn first_full_shift_after_partial(new_run: bool, grid_partial: bool) -> bool {
    // At 100 Hz a 100 ms observation contains 10 frames. The first proven callback
    // begins mid-observation, just as the native selection/linear receipt can.
    let mut pre = W5WindowTracker::new(100, 2);
    let mut post = W5WindowTracker::new(100, 2);
    let mut state = 0x03af_2ca5_u32;
    let samples: Vec<f64> = (0..102)
        .map(|_| {
            state = state.wrapping_mul(1664525).wrapping_add(1013904223);
            f64::from((state >> 10) as f32 / 4194304.0 - 0.5)
        })
        .collect();
    let mut views = (W5MeterWindows::default(), W5MeterWindows::default());
    for i in 0..5 {
        let cell = 10 * i;
        for (tracker, shift, gain, view) in [
            (&mut pre, 1, 1.0, &mut views.0),
            (&mut post, 0, 0.5, &mut views.1),
        ] {
            let skip = if i == 0 { 4 } else { 0 };
            if !grid_partial {
                tracker.accept_active(skip, None);
            }
            tracker.accept_active(
                10 - skip,
                Some(linear_post(
                    (cell + skip) as i64,
                    3,
                    5,
                    if new_run && i != 0 { 3 } else { 2 },
                )),
            );
            let begin = cell as usize + usize::from(grid_partial) * skip as usize;
            let start = 2 * (begin + shift);
            let end = 2 * (cell as usize + shift + 10);
            let data: Vec<_> = samples[start..end].iter().map(|x| x * gain).collect();
            *view = tracker.close_observed(&data, Some(cell as i64 + 10));
            if i == 0 {
                assert!(
                    view.short_400ms.is_none() && view.long_3s.is_none(),
                    "a partial observation provides a boundary, not a published window"
                );
            }
        }
    }
    assert!(views.0.short_400ms.is_some() && views.1.short_400ms.is_some());
    views
        .0
        .short_seal
        .unwrap()
        .contradicts(views.1.short_seal.unwrap())
}

#[test]
fn w5_first_full_window_keeps_only_the_adjacent_proven_frame_from_the_same_run() {
    for grid_partial in [false, true] {
        assert!(
            first_full_shift_after_partial(false, grid_partial),
            "actual preceding frame from same admitted run must be usable in first complete window"
        );
        assert!(
            !first_full_shift_after_partial(true, grid_partial),
            "do not borrow the preceding frame across a run change at the same project position"
        );
    }
}
