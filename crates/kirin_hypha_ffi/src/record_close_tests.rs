use super::*;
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
