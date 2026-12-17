// Included by io_thread_pre::tests: PRE test fixture entry points and closed-policy regression.

/// poll_record_signal の挙動を検証するため、tmp_kirin_base に依存しない薄いラッパー。
/// 実装と同じロジック（scan_signals_dir + target_pre_instance_id 単一 filter
/// + B-024 signal_state guard）を直接回す。
///
/// B-022 段階 3: daw_session_id filter 撤廃に追従。
/// B-024: signal_state guard を追加。既存テストは `SignalState::Active` を
/// 渡す `poll_with_base` に集約。signal_state ガードのテストは
/// `poll_with_base_state` 経由で `Bypassed` / `Inactive` を渡す。
#[allow(clippy::too_many_arguments)]
fn poll_with_base(
    base: &Path,
    record_sm: &Arc<RecordStateMachine>,
    recording: &Arc<AtomicBool>,
    record_acknowledged: &Arc<AtomicBool>,
    license: &Arc<License>,
    partner: &mut Option<PartnerInfo>,
    instance_id: &str,
) {
    poll_with_base_state(
        base,
        record_sm,
        recording,
        record_acknowledged,
        license,
        partner,
        instance_id,
        SignalState::Active,
    );
}

/// signal_state を明示指定する版。B-024 の signal_state guard をテスト
/// するために用意する (production の poll_record_signal と等価動作)。
#[allow(clippy::too_many_arguments)]
fn poll_with_base_state(
    base: &Path,
    record_sm: &Arc<RecordStateMachine>,
    recording: &Arc<AtomicBool>,
    record_acknowledged: &Arc<AtomicBool>,
    license: &Arc<License>,
    partner: &mut Option<PartnerInfo>,
    instance_id: &str,
    signal_state: SignalState,
) {
    poll_with_base_state_measure_ready(
        base,
        record_sm,
        recording,
        record_acknowledged,
        license,
        partner,
        instance_id,
        signal_state,
        true,
    );
}

#[cfg(not(feature = "keep-starts-test-open"))]
#[test]
fn closed_build_mirror_does_not_ack_legacy_post_pending() {
    let base = isolated_base();
    write_matching_pending(&base, "legacy-post");
    let sm = Arc::new(RecordStateMachine::new());
    let recording = Arc::new(AtomicBool::new(false));
    let ack = Arc::new(AtomicBool::new(false));
    let mut partner = None;
    poll_with_base_keep_policy(
        &base,
        &sm,
        &recording,
        &ack,
        &Arc::new(License::Os),
        &mut partner,
        TEST_PRE_IID,
        SignalState::Active,
        true,
        crate::NEW_KEEP_STARTS_ENABLED,
    );
    assert_eq!(sm.current(), RecordState::Watch);
    assert!(!recording.load(Ordering::Relaxed));
    assert!(!ack.load(Ordering::Relaxed));
    assert!(partner.is_none());
    let sig = record_signal::read_signal(&base, TEST_PH, "legacy-post").unwrap();
    assert_eq!(sig.status, SignalStatus::Pending);
}
