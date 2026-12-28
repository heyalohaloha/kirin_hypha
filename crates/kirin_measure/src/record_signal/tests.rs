use super::*;
use std::sync::atomic::{AtomicU64, Ordering};

fn isolated_dir() -> PathBuf {
    static COUNTER: AtomicU64 = AtomicU64::new(0);
    let n = COUNTER.fetch_add(1, Ordering::Relaxed);
    let pid = std::process::id();
    let dir = std::env::temp_dir().join(format!("kirin_signal_test_{pid}_{n}"));
    let _ = fs::remove_dir_all(&dir);
    fs::create_dir_all(&dir).unwrap();
    dir
}

fn write_pending_claiming_expected_and_clock(
    base_dir: &Path,
    project_hash: &str,
    post_instance_id: &str,
    target_pre_instance_id: String,
    daw_session_id: String,
    started_at_position_samples: Option<i64>,
) -> Result<RecordSignal, SignalError> {
    let generation = crate::capture_generation::CaptureGeneration::new_single(
        project_hash.to_string(),
        post_instance_id.to_string(),
        target_pre_instance_id.clone(),
        daw_session_id.clone(),
        std::process::id(),
    );
    write_pending_claiming_expected_and_clock_for_generation(
        base_dir,
        project_hash,
        post_instance_id,
        target_pre_instance_id,
        daw_session_id,
        started_at_position_samples,
        &generation,
    )
}

// ── スキーマ・パス ──────────────────────────────────────

#[test]
fn signal_status_serialization_is_lowercase() {
    let s = serde_json::to_string(&SignalStatus::Pending).unwrap();
    assert_eq!(s, "\"pending\"");
    let s = serde_json::to_string(&SignalStatus::Acknowledged).unwrap();
    assert_eq!(s, "\"acknowledged\"");
    let s = serde_json::to_string(&SignalStatus::Released).unwrap();
    assert_eq!(s, "\"released\"");
}

#[test]
fn release_reason_serialization_is_snake_case() {
    let s = serde_json::to_string(&ReleaseReason::ManualStop).unwrap();
    assert_eq!(s, "\"manual_stop\"");
    let s = serde_json::to_string(&ReleaseReason::AllStop).unwrap();
    assert_eq!(s, "\"all_stop\"");
    let s = serde_json::to_string(&ReleaseReason::IdleTimeout).unwrap();
    assert_eq!(s, "\"idle_timeout\"");
    let s = serde_json::to_string(&ReleaseReason::DropCommitted).unwrap();
    assert_eq!(s, "\"drop_committed\"");
}

#[test]
fn signal_roundtrip_preserves_all_fields() {
    let s = RecordSignal::new_pending(
        "post-001".into(),
        "pre-xyz".into(),
        "daw-uuid-1".into(),
        None,
        Some(12_345),
    );
    assert!(!s.session_id.is_empty());
    assert!(uuid::Uuid::parse_str(&s.session_id).is_ok());
    let json = serde_json::to_string(&s).unwrap();
    let back: RecordSignal = serde_json::from_str(&json).unwrap();
    assert_eq!(s, back);
}

#[test]
fn signal_path_uses_post_instance_id_as_filename() {
    let p = signal_path(Path::new("/tmp/kb"), "phash", "post-uuid-A");
    assert_eq!(p, Path::new("/tmp/kb/phash/record_signal/post-uuid-A.json"));
}

#[test]
fn target_signal_path_is_one_fixed_inbox_per_pre() {
    let p = target_signal_path(Path::new("/tmp/kb"), "pre-uuid-A");
    assert_eq!(p, Path::new("/tmp/kb/record_target/pre-uuid-A.json"));
}

// ── I/O ─────────────────────────────────────────────────

#[test]
fn write_pending_creates_file_with_pending_status() {
    let base = isolated_dir();
    let s = write_pending(&base, "ph", "post-1", "pre-1".into(), "daw-1".into()).unwrap();
    assert_eq!(s.status, SignalStatus::Pending);
    assert_eq!(s.requested_by, "post-1");
    assert_eq!(s.target_pre_instance_id, "pre-1");
    assert_eq!(s.daw_session_id, "daw-1");
    assert!(!s.session_id.is_empty());
    let loaded = read_signal(&base, "ph", "post-1").unwrap();
    assert_eq!(loaded, s);
    let (project_hash, post_iid, targeted) = read_target_signal(&base, "pre-1").unwrap();
    assert_eq!(project_hash, "ph");
    assert_eq!(post_iid, "post-1");
    assert_eq!(targeted, s);
}

#[test]
fn pending_publish_is_rolled_back_when_pre_inbox_cannot_commit() {
    let base = isolated_dir();
    let inbox = target_signal_path(&base, "pre-blocked");
    fs::create_dir_all(&inbox).unwrap();

    assert!(write_pending(&base, "ph", "post-1", "pre-blocked".into(), "daw-1".into()).is_err());
    assert!(
        read_signal(&base, "ph", "post-1").is_none(),
        "a PRE-invisible pending request must not survive as hidden canonical state"
    );
}

#[test]
fn write_pending_with_clock_persists_native_start_position() {
    let base = isolated_dir();
    let s = write_pending_with_expected_and_clock(
        &base,
        "ph",
        "post-1",
        "pre-1".into(),
        "daw-1".into(),
        None,
        Some(96_000),
    )
    .unwrap();

    let loaded = read_signal(&base, "ph", "post-1").unwrap();
    assert_eq!(s.started_at_position_samples, Some(96_000));
    assert_eq!(loaded.started_at_position_samples, Some(96_000));
}

#[test]
fn generation_signal_preserves_each_split_shells_local_daw_identity() {
    let base = isolated_dir();
    let generation = crate::capture_generation::CaptureGeneration::new_single(
        "project-vst".to_string(),
        "post-vst".to_string(),
        "pre-vst".to_string(),
        "originator-daw-au".to_string(),
        std::process::id(),
    );

    let signal = write_pending_claiming_expected_and_clock_for_generation(
        &base,
        "project-vst",
        "post-vst",
        "pre-vst".to_string(),
        "local-daw-vst".to_string(),
        None,
        &generation,
    )
    .expect("one host generation may bridge AU/VST instance-scoped DAW ids");
    assert_eq!(signal.daw_session_id, "local-daw-vst");
    assert_eq!(
        signal.capture_generation_id,
        generation.capture_generation_id
    );
}

#[test]
fn write_pending_claiming_expected_does_not_bind_previous_current_generation() {
    let base = isolated_dir();
    let expected = crate::record_expected::ExpectedWavMetadata {
        expected_duration_samples: 48_000,
        expected_sample_rate: 48_000,
        wav_time_reference_samples: None,
        wav_path: "/tmp/kirin-claim.wav".to_string(),
        bounce_id: "bounce-signal-claim".to_string(),
        created_at_ms: chrono::Utc::now().timestamp_millis(),
        wav_file_size: Some(1_000),
        wav_mtime_ms: chrono::Utc::now().timestamp_millis(),
        wav_hash: Some("hash-signal-claim".to_string()),
        consumed_at_ms: None,
        consumed_by_session_id: None,
    };
    crate::record_expected::write_expected_metadata(&base, "ph", &expected).unwrap();

    let s = write_pending_claiming_expected_and_clock(
        &base,
        "ph",
        "post-1",
        "pre-1".into(),
        "daw-1".into(),
        Some(96_000),
    )
    .unwrap();

    assert!(s.expected_wav.is_none());
    assert_eq!(s.started_at_position_samples, Some(96_000));
    assert_eq!(
        crate::record_expected::read_expected_metadata(&base, "ph").unwrap(),
        expected
    );
    let loaded = read_signal(&base, "ph", "post-1").unwrap();
    assert!(loaded.expected_wav.is_none());
    assert_eq!(
        crate::record_expected::claim_marker_closed_at_ms_for_session(&base, "ph", &s.session_id,)
            .unwrap(),
        Some(None)
    );
}

#[test]
fn expected_end_position_uses_started_position_plus_expected_duration_when_sample_rate_matches() {
    let expected = crate::record_expected::ExpectedWavMetadata {
        expected_duration_samples: 48_000,
        expected_sample_rate: 48_000,
        wav_time_reference_samples: None,
        wav_path: "/tmp/kirin-claim.wav".to_string(),
        bounce_id: "bounce-signal-end".to_string(),
        created_at_ms: chrono::Utc::now().timestamp_millis(),
        wav_file_size: Some(1_000),
        wav_mtime_ms: chrono::Utc::now().timestamp_millis(),
        wav_hash: Some("hash-signal-end".to_string()),
        consumed_at_ms: None,
        consumed_by_session_id: None,
    };
    let signal = RecordSignal::new_pending(
        "post-1".into(),
        "pre-1".into(),
        "daw-1".into(),
        Some(expected),
        Some(96_000),
    );

    assert_eq!(
        signal.expected_end_position_samples_for_sample_rate(48_000),
        Some(144_000)
    );
}

#[test]
fn expected_end_position_is_none_when_sample_rate_mismatches() {
    let expected = crate::record_expected::ExpectedWavMetadata {
        expected_duration_samples: 48_000,
        expected_sample_rate: 48_000,
        wav_time_reference_samples: None,
        wav_path: "/tmp/kirin-claim.wav".to_string(),
        bounce_id: "bounce-signal-end-mismatch".to_string(),
        created_at_ms: chrono::Utc::now().timestamp_millis(),
        wav_file_size: Some(1_000),
        wav_mtime_ms: chrono::Utc::now().timestamp_millis(),
        wav_hash: Some("hash-signal-end-mismatch".to_string()),
        consumed_at_ms: None,
        consumed_by_session_id: None,
    };
    let signal = RecordSignal::new_pending(
        "post-1".into(),
        "pre-1".into(),
        "daw-1".into(),
        Some(expected),
        Some(96_000),
    );

    assert_eq!(
        signal.expected_end_position_samples_for_sample_rate(96_000),
        None
    );
}

#[test]
fn write_pending_claiming_expected_continues_without_metadata() {
    let base = isolated_dir();

    let s = write_pending_claiming_expected_and_clock(
        &base,
        "ph",
        "post-1",
        "pre-1".into(),
        "daw-1".into(),
        Some(96_000),
    )
    .unwrap();

    assert_eq!(s.status, SignalStatus::Pending);
    assert!(s.expected_wav.is_none());
    assert_eq!(s.started_at_position_samples, Some(96_000));
    let loaded = read_signal(&base, "ph", "post-1").unwrap();
    assert_eq!(loaded, s);
}

#[test]
fn read_signal_missing_returns_none() {
    let base = isolated_dir();
    assert!(read_signal(&base, "ph", "post-x").is_none());
}

#[test]
fn read_signal_corrupt_returns_none() {
    let base = isolated_dir();
    let dir = signals_dir(&base, "ph");
    fs::create_dir_all(&dir).unwrap();
    fs::write(dir.join("post-x.json"), b"not json").unwrap();
    assert!(read_signal(&base, "ph", "post-x").is_none());
}

#[test]
fn mark_acknowledged_updates_status_and_returns_true() {
    let base = isolated_dir();
    let initial = write_pending(&base, "ph", "post-1", "pre-1".into(), "daw-1".into()).unwrap();
    let changed = mark_acknowledged(&base, "ph", "post-1").unwrap();
    assert!(changed);
    let loaded = read_signal(&base, "ph", "post-1").unwrap();
    assert_eq!(loaded.status, SignalStatus::Acknowledged);
    assert_eq!(
        loaded.daw_session_id, "daw-1",
        "daw_session_id preserved on transition"
    );
    assert_eq!(
        loaded.session_id, initial.session_id,
        "session_id preserved on transition"
    );
}

#[test]
fn started_at_preserved_across_transitions() {
    let base = isolated_dir();
    let initial = write_pending(&base, "ph", "post-1", "pre-1".into(), "daw-1".into()).unwrap();
    let first_started = initial.started_at.clone();
    assert!(!first_started.is_empty(), "started_at must be set");
    std::thread::sleep(std::time::Duration::from_millis(1100));
    mark_acknowledged(&base, "ph", "post-1").unwrap();
    let acked = read_signal(&base, "ph", "post-1").unwrap();
    assert_eq!(acked.started_at, first_started);
    assert!(
        !acked.t.is_empty(),
        "transition timestamp must remain populated"
    );
    mark_released(&base, "ph", "post-1").unwrap();
    let released = read_signal(&base, "ph", "post-1").unwrap();
    assert_eq!(released.started_at, first_started);
}

#[test]
fn legacy_schema_without_daw_session_id_defaults_to_empty() {
    let base = isolated_dir();
    let dir = signals_dir(&base, "ph");
    fs::create_dir_all(&dir).unwrap();
    let legacy = r#"{"status":"pending","requested_by":"post-1","target_pre_instance_id":"pre-1","t":"2026-01-01T00:00:00Z","started_at":"2026-01-01T00:00:00Z"}"#;
    fs::write(dir.join("post-1.json"), legacy).unwrap();
    let loaded = read_signal(&base, "ph", "post-1").unwrap();
    assert_eq!(loaded.daw_session_id, "");
}

#[test]
fn legacy_schema_without_session_id_defaults_to_empty() {
    let base = isolated_dir();
    let dir = signals_dir(&base, "ph");
    fs::create_dir_all(&dir).unwrap();
    let legacy = r#"{"status":"pending","requested_by":"post-1","target_pre_instance_id":"pre-1","daw_session_id":"daw-1","t":"2026-01-01T00:00:00Z","started_at":"2026-01-01T00:00:00Z"}"#;
    fs::write(dir.join("post-1.json"), legacy).unwrap();
    let loaded = read_signal(&base, "ph", "post-1").unwrap();
    assert_eq!(loaded.session_id, "");
}

/// B-023 段階 3: paired_pre_name 不在の旧 schema 読込で空文字 default に
/// なること (daw_session_id / started_at と同パターン / R-28 機能的沈黙)。
#[test]
fn legacy_schema_without_paired_pre_name_defaults_to_empty() {
    let base = isolated_dir();
    let dir = signals_dir(&base, "ph");
    fs::create_dir_all(&dir).unwrap();
    let legacy = r#"{"status":"acknowledged","requested_by":"post-1","target_pre_instance_id":"pre-1","daw_session_id":"daw-1","t":"2026-01-01T00:00:00Z","started_at":"2026-01-01T00:00:00Z"}"#;
    fs::write(dir.join("post-1.json"), legacy).unwrap();
    let loaded = read_signal(&base, "ph", "post-1").unwrap();
    assert_eq!(loaded.paired_pre_name, "");
    assert_eq!(loaded.status, SignalStatus::Acknowledged);
    assert_eq!(loaded.release_reason, None);
}

/// B-023 段階 3: mark_acknowledged_with_name で渡した name が
/// signal.paired_pre_name に永続化されること。
#[test]
fn mark_acknowledged_with_name_persists_name() {
    let base = isolated_dir();
    write_pending(&base, "ph", "post-1", "pre-1".into(), "daw-1".into()).unwrap();
    let changed = mark_acknowledged_with_name(&base, "ph", "post-1", "Studio Mix").unwrap();
    assert!(changed);
    let loaded = read_signal(&base, "ph", "post-1").unwrap();
    assert_eq!(loaded.status, SignalStatus::Acknowledged);
    assert_eq!(loaded.paired_pre_name, "Studio Mix");
}

/// B-023 段階 3: 既存 mark_acknowledged 呼出 (= wrapper) は paired_pre_name
/// を空文字で書く (新旧呼出共存の確認)。
#[test]
fn mark_acknowledged_legacy_calls_with_name_empty() {
    let base = isolated_dir();
    write_pending(&base, "ph", "post-1", "pre-1".into(), "daw-1".into()).unwrap();
    let changed = mark_acknowledged(&base, "ph", "post-1").unwrap();
    assert!(changed);
    let loaded = read_signal(&base, "ph", "post-1").unwrap();
    assert_eq!(loaded.status, SignalStatus::Acknowledged);
    assert_eq!(loaded.paired_pre_name, "");
}

#[test]
fn mark_released_updates_status() {
    let base = isolated_dir();
    write_pending(&base, "ph", "post-1", "pre-1".into(), "daw-1".into()).unwrap();
    mark_released(&base, "ph", "post-1").unwrap();
    let loaded = read_signal(&base, "ph", "post-1").unwrap();
    assert_eq!(loaded.status, SignalStatus::Released);
    assert_eq!(
        loaded.release_reason, None,
        "unqualified cleanup release must not authorize PRE stop"
    );
    assert!(!loaded.released_authorizes_pre_stop());
}

#[test]
fn mark_released_with_reason_authorizes_pre_stop() {
    let base = isolated_dir();
    write_pending(&base, "ph", "post-1", "pre-1".into(), "daw-1".into()).unwrap();
    mark_released_with_reason(&base, "ph", "post-1", ReleaseReason::AllStop).unwrap();
    let loaded = read_signal(&base, "ph", "post-1").unwrap();
    assert_eq!(loaded.status, SignalStatus::Released);
    assert_eq!(loaded.release_reason, Some(ReleaseReason::AllStop));
    assert!(loaded.released_authorizes_pre_stop());
}

#[test]
fn transition_on_missing_returns_false() {
    let base = isolated_dir();
    let changed = mark_acknowledged(&base, "ph", "post-x").unwrap();
    assert!(!changed);
}

#[test]
fn delete_signal_removes_file() {
    let base = isolated_dir();
    write_pending(&base, "ph", "post-1", "pre-1".into(), "daw-1".into()).unwrap();
    delete_signal(&base, "ph", "post-1").unwrap();
    assert!(read_signal(&base, "ph", "post-1").is_none());
}

#[test]
fn delete_signal_on_missing_is_ok() {
    let base = isolated_dir();
    delete_signal(&base, "ph", "post-x").unwrap();
}

/// B-027 段階 3-B α-7 / Group 2 (Gap-6 局所対処): 統合点 #2/#3/#4 の
/// 3 経路から重複呼出されても全て Ok で終わり、file が不在のまま安定する。
/// (#2 trigger_stop / #3 HyphaPost::drop / #4 IO Thread terminate)
#[test]
fn delete_signal_idempotent_under_repeated_calls() {
    let base = isolated_dir();
    write_pending(&base, "ph", "post-rep", "pre-1".into(), "daw-1".into()).unwrap();
    // 1 回目: 実削除
    delete_signal(&base, "ph", "post-rep").unwrap();
    assert!(read_signal(&base, "ph", "post-rep").is_none());
    // 2 回目以降: NotFound → Ok (冪等)
    delete_signal(&base, "ph", "post-rep").unwrap();
    delete_signal(&base, "ph", "post-rep").unwrap();
    assert!(read_signal(&base, "ph", "post-rep").is_none());
}

#[test]
fn deleting_old_post_does_not_remove_newer_pre_inbox_owner() {
    let base = isolated_dir();
    let old = write_pending(&base, "ph", "post-old", "pre-1".into(), "daw-1".into()).unwrap();
    let new = write_pending(&base, "ph", "post-new", "pre-1".into(), "daw-1".into()).unwrap();
    assert_ne!(old.session_id, new.session_id);

    delete_signal(&base, "ph", "post-old").unwrap();

    let (project_hash, owner, targeted) = read_target_signal(&base, "pre-1").unwrap();
    assert_eq!(project_hash, "ph");
    assert_eq!(owner, "post-new");
    assert_eq!(targeted.session_id, new.session_id);
}

#[test]
fn atomic_write_leaves_no_tmp_behind() {
    let base = isolated_dir();
    write_pending(&base, "ph", "post-1", "pre-1".into(), "daw-1".into()).unwrap();
    let final_path = signal_path(&base, "ph", "post-1");
    assert!(final_path.exists());
    assert_eq!(
        crate::atomic_file::remove_temp_siblings(&final_path).unwrap(),
        0
    );
}

// ── scan_signals_dir ────────────────────────────────────

#[test]
fn scan_signals_returns_empty_when_dir_missing() {
    let base = isolated_dir();
    let v = scan_signals_dir(&base, "ph");
    assert!(v.is_empty());
}

#[test]
fn scan_signals_returns_all_in_alphabetical_order() {
    let base = isolated_dir();
    write_pending(&base, "ph", "post-b", "pre-1".into(), "daw-1".into()).unwrap();
    write_pending(&base, "ph", "post-a", "pre-1".into(), "daw-1".into()).unwrap();
    write_pending(&base, "ph", "post-c", "pre-2".into(), "daw-1".into()).unwrap();
    let v = scan_signals_dir(&base, "ph");
    assert_eq!(v.len(), 3);
    assert_eq!(v[0].0, "post-a");
    assert_eq!(v[1].0, "post-b");
    assert_eq!(v[2].0, "post-c");
}

#[test]
fn scan_signals_skips_corrupt_and_non_json() {
    let base = isolated_dir();
    let dir = signals_dir(&base, "ph");
    fs::create_dir_all(&dir).unwrap();
    fs::write(dir.join("bad.json"), b"{ invalid").unwrap();
    fs::write(dir.join("readme.txt"), b"ignore me").unwrap();
    write_pending(&base, "ph", "post-good", "pre-1".into(), "daw-1".into()).unwrap();
    let v = scan_signals_dir(&base, "ph");
    assert_eq!(v.len(), 1);
    assert_eq!(v[0].0, "post-good");
}

// ── タイムアウト ────────────────────────────────────────

fn iso_ago(secs: i64, now: DateTime<Utc>) -> String {
    let t = now - chrono::Duration::seconds(secs);
    t.format("%Y-%m-%dT%H:%M:%SZ").to_string()
}

#[test]
fn timeout_fires_strictly_after_30s() {
    let now = Utc::now();
    let mut sig = RecordSignal::new_pending("p".into(), "r".into(), "d".into(), None, None);
    sig.t = iso_ago(30, now);
    assert!(!is_timed_out(&sig, now, ACK_TIMEOUT_SECONDS));
    sig.t = iso_ago(31, now);
    assert!(is_timed_out(&sig, now, ACK_TIMEOUT_SECONDS));
}

#[test]
fn timeout_not_considered_for_non_pending() {
    let now = Utc::now();
    let mut sig = RecordSignal::new_pending("p".into(), "r".into(), "d".into(), None, None);
    sig.t = iso_ago(3600, now);
    sig.status = SignalStatus::Acknowledged;
    assert!(!is_timed_out(&sig, now, ACK_TIMEOUT_SECONDS));
    sig.status = SignalStatus::Released;
    assert!(!is_timed_out(&sig, now, ACK_TIMEOUT_SECONDS));
}

#[test]
fn timeout_invalid_iso_is_false() {
    let now = Utc::now();
    let mut sig = RecordSignal::new_pending("p".into(), "r".into(), "d".into(), None, None);
    sig.t = "not-iso".to_string();
    assert!(!is_timed_out(&sig, now, ACK_TIMEOUT_SECONDS));
}

// ── シーケンス統合 ──────────────────────────────────────

#[test]
fn full_post_to_pre_handshake_sequence() {
    let base = isolated_dir();
    let sig = write_pending(&base, "ph", "post-1", "pre-1".into(), "daw-1".into()).unwrap();
    assert_eq!(sig.status, SignalStatus::Pending);
    assert_eq!(sig.daw_session_id, "daw-1");

    let targeted = read_target_signal(&base, "pre-1").unwrap();
    assert_eq!(targeted.0, "ph");
    assert_eq!(targeted.1, "post-1");
    assert_eq!(targeted.2.target_pre_instance_id, "pre-1");

    mark_acknowledged(&base, "ph", "post-1").unwrap();
    mark_released(&base, "ph", "post-1").unwrap();
    let after = read_signal(&base, "ph", "post-1").unwrap();
    assert_eq!(after.status, SignalStatus::Released);
    assert_eq!(after.session_id, sig.session_id);
    delete_signal(&base, "ph", "post-1").unwrap();
    assert!(read_signal(&base, "ph", "post-1").is_none());
    assert!(read_target_signal(&base, "pre-1").is_none());
}

// ── B-103: sweep_stale_pending_in（起動時 dead Pending 掃除）─────────────────────

/// status を保ったまま `t` を `secs_ago` 古くする（stale fixture 作成）。`now` 共有で境界を厳密化。
fn backdate_signal_t(base: &Path, ph: &str, post_iid: &str, now: DateTime<Utc>, secs_ago: i64) {
    let mut sig = read_signal(base, ph, post_iid).expect("signal exists");
    sig.t = iso_ago(secs_ago, now);
    write_signal(base, ph, post_iid, &sig).unwrap();
}

/// 古い Pending（age > STALE_PENDING_SECS）だけ掃除し、fresh Pending と Acknowledged は保持。
#[test]
fn sweep_stale_pending_removes_only_dead_pending() {
    let base = isolated_dir();
    let now = Utc::now();
    // (a) stale Pending（書込 POST 消失相当）: t を STALE_PENDING_SECS+10 古く。
    write_pending(&base, "ph", "post-stale", "pre-x".into(), "daw".into()).unwrap();
    backdate_signal_t(&base, "ph", "post-stale", now, STALE_PENDING_SECS + 10);
    // (b) fresh Pending（進行中 Record）: t=now。
    write_pending(&base, "ph", "post-fresh", "pre-x".into(), "daw".into()).unwrap();
    // (c) Acknowledged（古くても対象外＝生記録扱い）。
    write_pending(&base, "ph", "post-ack", "pre-y".into(), "daw".into()).unwrap();
    mark_acknowledged(&base, "ph", "post-ack").unwrap();
    backdate_signal_t(&base, "ph", "post-ack", now, STALE_PENDING_SECS + 10);

    let cleared = sweep_stale_pending_in(&base, now, STALE_PENDING_SECS);
    assert_eq!(cleared, 1, "stale Pending 1 件のみ掃除");
    assert!(
        read_signal(&base, "ph", "post-stale").is_none(),
        "stale Pending は削除"
    );
    assert!(
        read_signal(&base, "ph", "post-fresh").is_some(),
        "fresh Pending は保持"
    );
    assert!(
        read_signal(&base, "ph", "post-ack").is_some(),
        "Acknowledged は保持（age 無関係）"
    );
}

/// しきい値ちょうど(=stale_secs)は保持、超過(+1)で掃除（is_timed_out と同じ strict-greater 境界）。
#[test]
fn sweep_stale_pending_boundary() {
    let base = isolated_dir();
    let now = Utc::now();
    write_pending(&base, "ph", "post-edge", "pre".into(), "daw".into()).unwrap();
    backdate_signal_t(&base, "ph", "post-edge", now, STALE_PENDING_SECS);
    assert_eq!(
        sweep_stale_pending_in(&base, now, STALE_PENDING_SECS),
        0,
        "境界ちょうど = 保持"
    );
    backdate_signal_t(&base, "ph", "post-edge", now, STALE_PENDING_SECS + 1);
    assert_eq!(
        sweep_stale_pending_in(&base, now, STALE_PENDING_SECS),
        1,
        "超過 = 掃除"
    );
}

fn generation_for_signal(post: &str) -> crate::capture_generation::CaptureGeneration {
    crate::capture_generation::CaptureGeneration::new_single(
        "ph".into(),
        post.into(),
        "pre-1".into(),
        "daw-1".into(),
        std::process::id(),
    )
}

#[test]
fn released_generation_member_cannot_ack_or_rearm() {
    let base = isolated_dir();
    let generation = generation_for_signal("post-monotonic");
    write_pending_claiming_expected_and_clock_for_generation(
        &base,
        "ph",
        "post-monotonic",
        "pre-1".into(),
        "daw-1".into(),
        None,
        &generation,
    )
    .unwrap();
    mark_acknowledged(&base, "ph", "post-monotonic").unwrap();
    mark_released_with_reason(&base, "ph", "post-monotonic", ReleaseReason::AllStop).unwrap();

    assert!(!mark_acknowledged(&base, "ph", "post-monotonic").unwrap());
    let error = write_pending_claiming_expected_and_clock_for_generation(
        &base,
        "ph",
        "post-monotonic",
        "pre-1".into(),
        "daw-1".into(),
        None,
        &generation,
    )
    .expect_err("the same immutable member must not return to Pending");
    assert!(matches!(
        error,
        SignalError::Io(ref error) if error.kind() == io::ErrorKind::AlreadyExists
    ));
    assert_eq!(
        read_signal(&base, "ph", "post-monotonic").unwrap().status,
        SignalStatus::Released
    );
}

#[test]
fn new_generation_replaces_released_member_with_new_session() {
    let base = isolated_dir();
    let first = generation_for_signal("post-next");
    let first_signal = write_pending_claiming_expected_and_clock_for_generation(
        &base,
        "ph",
        "post-next",
        "pre-1".into(),
        "daw-1".into(),
        None,
        &first,
    )
    .unwrap();
    mark_released_with_reason(&base, "ph", "post-next", ReleaseReason::ManualStop).unwrap();

    let second = generation_for_signal("post-next");
    let second_signal = write_pending_claiming_expected_and_clock_for_generation(
        &base,
        "ph",
        "post-next",
        "pre-1".into(),
        "daw-1".into(),
        None,
        &second,
    )
    .unwrap();

    assert_ne!(
        second_signal.capture_generation_id,
        first_signal.capture_generation_id
    );
    assert_ne!(second_signal.session_id, first_signal.session_id);
    assert_eq!(second_signal.status, SignalStatus::Pending);
}

#[test]
fn terminal_generation_rejects_member_arm_without_time_expiry() {
    let base = isolated_dir();
    let generation = generation_for_signal("post-terminal");
    crate::capture_generation_lifecycle::mark_generation_terminal(
        &base,
        &generation,
        crate::capture_generation_lifecycle::GenerationTerminalReason::DropCommitted,
    )
    .unwrap();

    let error = write_pending_claiming_expected_and_clock_for_generation(
        &base,
        "ph",
        "post-terminal",
        "pre-1".into(),
        "daw-1".into(),
        None,
        &generation,
    )
    .expect_err("terminality, not elapsed time, owns authorization");
    assert!(matches!(
        error,
        SignalError::Io(ref error) if error.kind() == io::ErrorKind::AlreadyExists
    ));
    assert!(read_signal(&base, "ph", "post-terminal").is_none());
}

#[test]
fn stale_callbacks_cannot_ack_or_release_the_next_generation() {
    let base = isolated_dir();
    let first = generation_for_signal("post-stale-callback");
    let first_signal = write_pending_claiming_expected_and_clock_for_generation(
        &base,
        "ph",
        "post-stale-callback",
        "pre-1".into(),
        "daw-1".into(),
        None,
        &first,
    )
    .unwrap();
    mark_released_with_reason(
        &base,
        "ph",
        "post-stale-callback",
        ReleaseReason::ManualStop,
    )
    .unwrap();

    let second = generation_for_signal("post-stale-callback");
    let second_signal = write_pending_claiming_expected_and_clock_for_generation(
        &base,
        "ph",
        "post-stale-callback",
        "pre-1".into(),
        "daw-1".into(),
        None,
        &second,
    )
    .unwrap();

    assert!(!mark_acknowledged_with_name_if_current(
        &base,
        "ph",
        "post-stale-callback",
        "Old PRE",
        Some(&first_signal),
    )
    .unwrap());
    assert!(!mark_released_with_reason_if_current(
        &base,
        "ph",
        "post-stale-callback",
        &first_signal,
        ReleaseReason::AllStop,
    )
    .unwrap());

    let current = read_signal(&base, "ph", "post-stale-callback").unwrap();
    assert_eq!(current, second_signal);
    assert_eq!(current.status, SignalStatus::Pending);
}

#[test]
fn terminal_generation_cannot_be_acknowledged_by_a_delayed_pre_poll() {
    let base = isolated_dir();
    let generation = generation_for_signal("post-terminal-ack");
    let pending = write_pending_claiming_expected_and_clock_for_generation(
        &base,
        "ph",
        "post-terminal-ack",
        "pre-1".into(),
        "daw-1".into(),
        None,
        &generation,
    )
    .unwrap();
    crate::capture_generation_lifecycle::mark_generation_terminal(
        &base,
        &generation,
        crate::capture_generation_lifecycle::GenerationTerminalReason::AllStop,
    )
    .unwrap();

    assert!(!mark_acknowledged_with_name_if_current(
        &base,
        "ph",
        "post-terminal-ack",
        "PRE",
        Some(&pending),
    )
    .unwrap());
    assert_eq!(
        read_signal(&base, "ph", "post-terminal-ack")
            .unwrap()
            .status,
        SignalStatus::Pending
    );
}
