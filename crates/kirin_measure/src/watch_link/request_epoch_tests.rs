//! Pure admission tests: no filesystem, sleeps, editor, or transport.
use super::*;

fn sample(wall_ms: u64, mono_ms: u64) -> Clock {
    Clock { wall_ms, mono_ms }
}

fn scope() -> Target {
    Target {
        instance_id: "fixture-instance".into(),
        daw_session_id: "fixture-session".into(),
        host_process_id: 1,
        watch_owner_id: "00000000-0000-4000-8000-000000000317".into(),
    }
}

fn snapshot() -> Now {
    Now {
        target: scope(),
        editor_generation: Some(1),
        window_since: Some(sample(0, 0)),
        visible_page: super::super::super::WatchView::from_codes(1, 1, 1, 0)
            .map(|v| v.request_page()),
        visible_page_seq: Some(4),
        user_touch_mono_ms: None,
        conditions: Conditions {
            enabled: true,
            ..Default::default()
        },
        clock: sample(11_000, 9_000),
        deadline_wall_ms: 11_000,
        resume_after_wall_ms: 0,
        enabled_since: Some(sample(10_000, 8_000)),
    }
}

fn intent(issued_at_ms: u64) -> Envelope {
    Envelope {
        version: 1,
        request_id: "00000000-0000-4000-8000-000000000318".into(),
        kind: "view/1".into(),
        target: scope(),
        issuer: Issuer {
            product: "kirin-os".into(),
            device: "fixture".into(),
            epoch: "fixture".into(),
        },
        issued_at_ms,
        ttl_ms: 3_000,
        fields: serde_json::json!({"view":{"domain":"time","page":"history",
            "target":"absolute","time_range":"30s"}})
        .as_object()
        .unwrap()
        .clone(),
    }
}

fn decide(intent: &Envelope, now: &Now) -> Decision {
    evaluate(
        intent,
        now,
        &[super::super::super::request_view::REGISTRATION],
    )
}

#[test]
fn watch_old_epoch_and_equal_millisecond_are_not_admitted() {
    let now = snapshot();
    for issued_at in [9_999, 10_000] {
        assert!(
            matches!(
                decide(&intent(issued_at), &now),
                Decision::Decline(Code::Expired)
            ),
            "issuer time not proven after the local enable epoch"
        );
    }
}

#[test]
fn watch_new_exact_owner_works_and_other_owner_still_refused() {
    let now = snapshot();
    let mut request = intent(10_001);
    assert!(matches!(decide(&request, &now), Decision::Apply(_)));
    request.target.watch_owner_id = "00000000-0000-4000-8000-000000000319".into();
    assert!(matches!(
        decide(&request, &now),
        Decision::Decline(Code::NotTarget)
    ));
}

#[test]
fn watch_default_off_and_unproven_clocks_fail_closed() {
    let mut now = snapshot();
    now.conditions = Conditions::default();
    assert!(!now.permits_read());
    assert!(matches!(
        decide(&intent(10_001), &now),
        Decision::Decline(Code::Off)
    ));
    now.conditions.enabled = true;
    now.enabled_since = None;
    assert!(matches!(
        decide(&intent(10_001), &now),
        Decision::Decline(Code::Expired)
    ));
    now.enabled_since = Some(sample(10_000, 8_000));
    now.clock.mono_ms = 7_999;
    assert!(matches!(
        decide(&intent(10_001), &now),
        Decision::Decline(Code::Expired)
    ));
    now.clock = sample(9_999, 9_000);
    assert!(matches!(
        decide(&intent(9_998), &now),
        Decision::Decline(Code::Expired)
    ));
}

#[test]
fn watch_admitted_plan_cannot_finish_in_another_opt_in_epoch() {
    let mut now = snapshot();
    let Decision::Apply(plan) = decide(&intent(10_001), &now) else {
        panic!("the new requested view should be admitted in the active epoch");
    };
    assert!(!expired(&plan, &now));
    now.enabled_since = Some(sample(11_000, 9_000));
    now.clock = sample(11_001, 9_001);
    assert!(
        expired(&plan, &now),
        "the original deadline has not elapsed"
    );
}

#[test]
fn watch_deadline_advances_with_the_verified_clock_floor() {
    let mut now = snapshot();
    let Decision::Apply(plan) = decide(&intent(10_001), &now) else {
        panic!("exact current scope");
    };
    assert!(!expired(&plan, &now));
    // The logical deadline reaches its end even if the sampled wall time is
    // slightly behind the monotonic projection. No machine clock is involved.
    now.deadline_wall_ms = plan.expires_wall_ms;
    assert!(expired(&plan, &now));
}

#[test]
fn watch_new_requests_resume_after_a_verified_clock_interval_without_opt_in_churn() {
    let mut now = snapshot();
    let initial = now.enabled_since;
    now.clock = sample(3_610_002, 9_002);
    now.deadline_wall_ms = now.clock.wall_ms;
    now.resume_after_wall_ms = 3_610_000;
    for prior in [11_000, 3_610_000] {
        assert!(matches!(
            decide(&intent(prior), &now),
            Decision::Decline(Code::Expired)
        ));
    }
    assert!(matches!(
        decide(&intent(3_610_001), &now),
        Decision::Apply(_)
    ));
    assert_eq!(now.enabled_since, initial);

    // A corrected clock must first leave the formerly occupied wall-time range.
    now.clock = sample(20_000, 10_000);
    now.deadline_wall_ms = now.clock.wall_ms;
    now.resume_after_wall_ms = 30_100;
    assert!(matches!(
        decide(&intent(30_100), &now),
        Decision::Decline(Code::Expired)
    ));
    now.clock = sample(30_102, 20_102);
    now.deadline_wall_ms = now.clock.wall_ms;
    assert!(matches!(
        decide(&intent(30_100), &now),
        Decision::Decline(Code::Expired)
    ));
    assert!(matches!(decide(&intent(30_101), &now), Decision::Apply(_)));
    assert_eq!(now.enabled_since, initial);
}

#[test]
fn watch_request_must_belong_to_the_current_editor_epoch() {
    let mut now = snapshot();
    now.editor_generation = Some(2);
    now.window_since = Some(sample(10_500, 8_500));
    for prior in [10_499, 10_500] {
        assert!(matches!(
            decide(&intent(prior), &now),
            Decision::Decline(Code::Closed)
        ));
    }
    assert!(matches!(decide(&intent(10_501), &now), Decision::Apply(_)));
    now.window_since = None;
    assert!(matches!(
        decide(&intent(10_501), &now),
        Decision::Decline(Code::Closed)
    ));
}

#[test]
fn watch_admitted_request_expires_on_either_clock_in_six_gap_cases() {
    let initial = snapshot();
    let Decision::Apply(plan) = decide(&intent(11_000), &initial) else {
        panic!("exact current request");
    };
    for gap in [500, 1_100, 3_000, 10_000, 60_000, 28_800_000] {
        for mono_gap in [0, gap] {
            let mut now = snapshot();
            now.clock = sample(
                initial.clock.wall_ms + gap,
                initial.clock.mono_ms + mono_gap,
            );
            now.deadline_wall_ms = now.clock.wall_ms;
            assert_eq!(expired(&plan, &now), gap >= 3_000);
        }
    }
}
