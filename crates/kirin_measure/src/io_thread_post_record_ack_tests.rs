use super::*;
use crate::record::RecordState;
use crate::record_expected::ExpectedWavMetadata;
use crate::record_signal::{RecordSignal, SignalStatus};
use crate::RecordDisplayStatus;
use std::sync::atomic::{AtomicU64, Ordering};

const TEST_PH: &str = "ph";
const TEST_POST_IID: &str = "post-iid";

fn isolated_base(tag: &str) -> PathBuf {
    static COUNTER: AtomicU64 = AtomicU64::new(0);
    let n = COUNTER.fetch_add(1, Ordering::Relaxed);
    let pid = std::process::id();
    let dir = std::env::temp_dir().join(format!("kirin_ack_barrier_{pid}_{n}_{tag}"));
    let _ = fs::remove_dir_all(&dir);
    fs::create_dir_all(&dir).unwrap();
    dir
}

fn expected_wav() -> ExpectedWavMetadata {
    ExpectedWavMetadata {
        expected_duration_samples: 48_000,
        expected_sample_rate: 48_000,
        wav_time_reference_samples: None,
        wav_path: "/tmp/kirin-post-ack-test.wav".to_string(),
        bounce_id: "test-bounce".to_string(),
        created_at_ms: chrono::Utc::now().timestamp_millis(),
        wav_file_size: Some(1),
        wav_mtime_ms: chrono::Utc::now().timestamp_millis(),
        wav_hash: Some("test-wav-hash".to_string()),
        consumed_at_ms: None,
        consumed_by_session_id: None,
    }
}

fn write_ack(base: &Path, started_at: &str) {
    write_ack_with_expected(base, started_at, Some(expected_wav()));
}

fn write_ack_with_expected(
    base: &Path,
    started_at: &str,
    expected_wav: Option<ExpectedWavMetadata>,
) {
    let signal = RecordSignal {
        status: SignalStatus::Acknowledged,
        requested_by: TEST_POST_IID.to_string(),
        target_pre_instance_id: "pre-iid".to_string(),
        daw_session_id: "daw-1".to_string(),
        session_id: "session-post-ack".to_string(),
        capture_generation_id: String::new(),
        generation_started_at_ms: 0,
        t: "2026-07-05T00:00:00Z".to_string(),
        started_at: started_at.to_string(),
        started_at_position_samples: None,
        paired_pre_name: "PRE".to_string(),
        release_reason: None,
        expected_wav,
    };
    crate::record_signal::write_signal(base, TEST_PH, TEST_POST_IID, &signal).unwrap();
}

#[test]
fn exact_generation_member_accepts_instance_scoped_au_vst_daw_ids() {
    let base = isolated_base("split-au-vst-daw-id");
    let generation = crate::CaptureGeneration::new_single_named(
        TEST_PH.to_string(),
        TEST_POST_IID.to_string(),
        "pre-iid".to_string(),
        "originator-au-daw-id".to_string(),
        crate::current_host_process_id(),
        Some("2Mix".to_string()),
    );
    let member = generation.members[0].clone();
    let mut transaction =
        crate::CaptureGenerationTransaction::begin(&base, &generation).expect("generation lock");
    transaction.stage().expect("producer preparation");
    let signal = RecordSignal {
        status: SignalStatus::Acknowledged,
        requested_by: TEST_POST_IID.to_string(),
        target_pre_instance_id: member.pre_instance_id.clone(),
        daw_session_id: "remote-vst-daw-id".to_string(),
        session_id: member.record_session_id,
        capture_generation_id: generation.capture_generation_id.clone(),
        generation_started_at_ms: generation.started_at_ms,
        t: "2026-07-15T00:00:00Z".to_string(),
        started_at: "2026-07-15T00:00:00Z".to_string(),
        started_at_position_samples: None,
        paired_pre_name: "2Mix".to_string(),
        release_reason: None,
        expected_wav: None,
    };

    assert!(post_ack_generation_is_authorized(
        &base,
        TEST_PH,
        TEST_POST_IID,
        &signal,
    ));
}

#[test]
fn an_aborted_record_returns_to_watch() {
    let base = isolated_base("aborted-generation");
    let generation = crate::CaptureGeneration::new_single_named(
        TEST_PH.to_string(),
        TEST_POST_IID.to_string(),
        "pre-iid".to_string(),
        "daw-1".to_string(),
        crate::current_host_process_id(),
        Some("2Mix".to_string()),
    );
    let member = generation.members[0].clone();
    let mut transaction =
        crate::CaptureGenerationTransaction::begin(&base, &generation).expect("generation lock");
    transaction.stage().expect("producer preparation");
    let signal = RecordSignal {
        status: SignalStatus::Acknowledged,
        requested_by: TEST_POST_IID.to_string(),
        target_pre_instance_id: member.pre_instance_id.clone(),
        daw_session_id: "daw-1".to_string(),
        session_id: member.record_session_id.clone(),
        capture_generation_id: generation.capture_generation_id.clone(),
        generation_started_at_ms: generation.started_at_ms,
        t: "2026-07-15T00:00:00Z".to_string(),
        started_at: "2026-07-15T00:00:00Z".to_string(),
        started_at_position_samples: None,
        paired_pre_name: "2Mix".to_string(),
        release_reason: None,
        expected_wav: None,
    };
    crate::record_signal::write_signal(&base, TEST_PH, TEST_POST_IID, &signal).unwrap();
    let sm = Arc::new(RecordStateMachine::new());
    let pair_label = Arc::new(Mutex::new(String::new()));
    let record_ingress = crate::RecordIngress::new(16);
    let poll = || {
        poll_record_signal_ack_with_base(
            &base,
            TEST_PH,
            TEST_POST_IID,
            48_000,
            &sm,
            &pair_label,
            &record_ingress,
        )
    };
    poll();
    {
        assert_eq!(
            sm.current(),
            RecordState::Watch,
            "a current ACK alone cannot start Record"
        );
        // Exercise the abort of an existing Record independently of the ACK.
        sm.try_enter_record_started_at_clock_window_transaction(
            crate::License::Os,
            generation.started_at_ms,
            None,
            None,
            member.record_session_id.clone(),
        )
        .unwrap();
        *pair_label.lock().unwrap() = "PRE".into();
    }
    let display_generation = sm.generation();
    // The readiness deadline passed: the uncommitted transaction aborts its generation.
    drop(transaction);
    poll();
    assert_eq!(
        sm.current(),
        RecordState::Watch,
        "no Record survives an aborted Record"
    );
    // An aborted Record has no result: its display ends without one, and the Measure Thread's
    // late drain of the same generation cannot finalize a short Record there.
    let aborted_display = || sm.try_record_display_snapshot().expect("display");
    assert_eq!(aborted_display().status, RecordDisplayStatus::Dismissed);
    sm.finalize_record_display(display_generation, None);
    assert_eq!(aborted_display().status, RecordDisplayStatus::Dismissed);
    assert!(
        !pair_label.lock().unwrap().is_empty(),
        "the pair stays selected"
    );
    // A later poll of the same released signal never re-arms it.
    poll();
    assert_eq!(sm.current(), RecordState::Watch);
}

/// A restored POST instance can encounter a legacy ACK with no active lease or closed marker.
#[test]
fn legacy_ack_never_arms_restored_post() {
    let base = isolated_base("closed-restored-legacy-ack");
    write_ack(&base, "2026-07-05T00:00:00Z");
    let sm = Arc::new(RecordStateMachine::new());
    let pair_label = Arc::new(Mutex::new(String::new()));
    let record_ingress = crate::RecordIngress::new(16);
    poll_record_signal_ack_with_base(
        &base,
        TEST_PH,
        TEST_POST_IID,
        48_000,
        &sm,
        &pair_label,
        &record_ingress,
    );
    assert_eq!(
        sm.current(),
        RecordState::Watch,
        "a restored POST must ignore an old ACK"
    );
}

#[test]
fn unrelated_ack_does_not_relabel_open_post_record() {
    for (active_session, expect_old_label) in
        [("different-open-record", true), ("session-post-ack", false)]
    {
        let base = isolated_base(active_session);
        write_ack(&base, "2026-07-05T00:00:00Z");
        let sm = Arc::new(RecordStateMachine::new());
        sm.try_enter_record_started_at_clock_window_transaction(
            crate::License::Os,
            1,
            None,
            None,
            active_session.to_string(),
        )
        .unwrap();
        let label = Arc::new(Mutex::new("current take".to_string()));
        let previous_generation = sm.generation();
        poll_record_signal_ack_with_base(
            &base,
            TEST_PH,
            TEST_POST_IID,
            48_000,
            &sm,
            &label,
            &crate::RecordIngress::new(16),
        );
        assert_eq!(sm.generation(), previous_generation);
        assert_eq!(sm.record_session_id().as_deref(), Some(active_session));
        assert_eq!(
            label.lock().unwrap().as_str() == "current take",
            expect_old_label,
            "only the same acknowledged session may refresh the label",
        );
    }
}
