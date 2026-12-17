use super::*;

#[test]
fn armed_survives_ui_poll_before_first_record_ack() {
    assert!(!keep_phase_is_closed(KIRIN_KEEP_PHASE_ARMED, 4, 3, false));
}

#[test]
fn armed_survives_while_its_exact_record_generation_is_open() {
    assert!(!keep_phase_is_closed(KIRIN_KEEP_PHASE_ARMED, 4, 4, true));
}

#[test]
fn armed_retires_only_after_its_exact_record_generation_closed() {
    assert!(keep_phase_is_closed(KIRIN_KEEP_PHASE_ARMED, 4, 4, false));
    assert!(keep_phase_is_closed(KIRIN_KEEP_PHASE_ARMED, 4, 5, false));
    assert!(!keep_phase_is_closed(
        KIRIN_KEEP_PHASE_PREPARING,
        4,
        4,
        false
    ));
}

#[test]
fn stop_closes_record_but_preserves_exact_pre_for_post_stop_drop() {
    let record_sm = RecordStateMachine::new();
    record_sm.try_enter_record(License::Os).unwrap();
    let paired_pre_target = Mutex::new(Some("pre-exact".to_string()));

    resolve_and_exit_stop(
        &record_sm,
        &RecordIngress::new(32),
        &paired_pre_target,
        "",
        "",
        Some(ReleaseReason::ManualStop),
    );

    assert!(!record_sm.is_recording());
    assert_eq!(
        paired_pre_target.lock().unwrap().as_deref(),
        Some("pre-exact"),
        "closed-session Drop polling must retain its deterministic PRE address"
    );
}
