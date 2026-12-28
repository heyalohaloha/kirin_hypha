// Included by io_thread_pre::tests. Only the older barrier fixtures simulate admission.

/// 計測準備の試験に使う。復元の試験は実際の poll_record_signal を呼ぶ。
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
/// するために用意する。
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

fn assert_restored_pre_stays_in_watch(base: &Path, post: &str, expected: SignalStatus) {
    let (project, sender, before) = record_signal::read_target_signal(base, TEST_PRE_IID).unwrap();
    assert_eq!(project, TEST_PH);
    assert_eq!(sender, post);
    assert_eq!(before.status, expected);
    let sm = Arc::new(RecordStateMachine::new());
    let recording = Arc::new(AtomicBool::new(false));
    let ack = Arc::new(AtomicBool::new(false));
    let mut partner = None;
    let ingress = crate::RecordIngress::new(32);
    let generation = sm.generation();
    for state in [
        SignalState::Inactive,
        SignalState::Active,
        SignalState::Bypassed,
        SignalState::Active,
    ] {
        poll_record_signal(
            base,
            TEST_PH,
            TEST_PRE_IID,
            &sm,
            &recording,
            &ack,
            &LiveLicense::new(License::Os),
            &mut partner,
            "PRE",
            &Arc::new(crate::SignalStateWord::new(state)),
            48_000,
            &ingress,
        );
        assert_eq!(sm.current(), RecordState::Watch);
        assert_eq!(sm.generation(), generation);
        assert!(!recording.load(Ordering::Relaxed));
        assert!(!ack.load(Ordering::Relaxed));
        assert!(partner.is_none());
        assert_eq!(
            record_signal::read_signal(base, TEST_PH, post).unwrap(),
            before
        );
        assert_eq!(
            record_signal::read_target_signal(base, TEST_PRE_IID)
                .unwrap()
                .2,
            before
        );
    }
}

#[test]
fn legacy_post_pending_does_not_arm_pre() {
    let dir = tempfile::tempdir().unwrap();
    let base = dir.path();
    write_matching_pending(base, "legacy-post");
    assert_restored_pre_stays_in_watch(base, "legacy-post", SignalStatus::Pending);
    assert!(record_signal::mark_acknowledged(base, TEST_PH, "legacy-post").unwrap());
    assert_restored_pre_stays_in_watch(base, "legacy-post", SignalStatus::Acknowledged);
}

#[test]
fn matching_preparation_on_disk_cannot_start_a_restored_pre() {
    let dir = tempfile::tempdir().unwrap();
    let base = dir.path();
    let post = "restored-post";
    let generation = crate::CaptureGeneration::new_single(
        TEST_PH.into(),
        post.into(),
        TEST_PRE_IID.into(),
        TEST_DAW.into(),
        crate::current_host_process_id(),
    );
    let mut tx = crate::CaptureGenerationTransaction::begin(base, &generation).unwrap();
    tx.stage().unwrap();
    let signal = record_signal::write_pending_claiming_expected_and_clock_for_generation(
        base,
        TEST_PH,
        post,
        TEST_PRE_IID.into(),
        TEST_DAW.into(),
        None,
        &generation,
    )
    .unwrap();
    assert!(signal_generation_is_authorized(
        base,
        TEST_PH,
        post,
        TEST_PRE_IID,
        &signal
    ));
    assert_restored_pre_stays_in_watch(base, post, SignalStatus::Pending);
}
