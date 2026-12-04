//! kirin_measure — napi-rs非依存でAudio Threadから隔離したKirin Hypha共通計測ライブラリ。
mod absolute_level;
pub mod absolute_timeline;
pub mod all_keep_signal;
pub mod all_stop_signal;
mod analysis_exchange_protocol;
mod analysis_exchange_transport;
mod analysis_lease;
mod atomic_claim;
pub mod atomic_file;
pub mod attack_perception;
pub mod attack_runtime;
mod broadcast_edge;
pub mod candidate_tail;
mod capture_clock;
pub mod capture_contract;
pub mod capture_generation;
pub mod capture_generation_lifecycle;
pub mod capture_generation_tx;
pub mod channel_identity;
pub mod channel_layout;
pub mod cleanup;
mod comparison_state;
pub mod delta;
pub mod engine;
pub mod exclusion;
pub mod hardware;
pub mod identity;
pub mod ingest_contract;
pub mod io_thread_post;
pub mod io_thread_pre;
pub mod license;
pub mod live_match_span;
pub mod local_blind_capture_protocol;
pub mod local_blind_capture_result;
pub mod log_bands;
mod measure_json;
pub mod measure_thread;
mod meter_clock;
pub mod meter_delta_history;
pub mod meter_history;
mod meter_history_decimation;
pub mod meter_session;
pub mod mono_sum;
pub mod pair_claim_index;
pub mod pair_commit_budget;
pub mod pair_operation_group;
mod pair_ownership_lease;
mod pair_ownership_marker;
pub mod pair_status;
pub mod pairing_scope;
pub mod path_identity;
pub mod perceptual;
mod perceptual_difference_timeline;
pub mod phase_d;
pub mod plugin_data;
pub mod post_candidates;
pub mod pre_candidates;
pub mod pre_discovery;
mod pre_pair_status;
pub mod preset;
pub mod preset_dispatch;
pub mod preset_v2;
mod project_audition_lease;
mod raw_pre_roll;
pub mod record;
pub mod record_clock;
mod record_display;
pub mod record_drop_commit;
mod record_entry_lock;
pub mod record_expected;
pub mod record_ingress;
pub mod record_mark;
mod record_measure_engines;
pub mod record_signal;
mod record_spool;
pub mod record_take;
pub mod record_writer;
mod record_writer_claim;
pub mod reference_gain;
pub mod resampler;
pub mod reservation;
pub mod space_decay;
pub mod spectrum;
mod spectrum_difference_timeline;
pub mod spectrum_exchange;
mod spectrum_exchange_worker;
mod spectrum_mid_side;
pub mod spectrum_runtime;
pub mod stereo_meter;
pub mod storage;
mod sync_recovery;
pub mod trace_alignment;
mod trace_clock_resolution;
mod trace_content_clock;
mod transient_layout;
mod transient_odf;
mod transient_superflux;
mod transient_superflux_reference;
pub mod watch_link;
pub mod watch_max;
pub mod watch_playback_pass;
mod watch_snapshot_lease;
pub mod watchdog;
mod watchdog_handoff;
pub use absolute_timeline::{
    AbsoluteContinuousAnalyzer, AbsoluteError, AbsoluteFrame, AbsoluteTimeline,
    ABSOLUTE_PRESENTATION_HZ, ABSOLUTE_SCHEMA_VERSION, ABSOLUTE_TIMELINE_CAPACITY,
};
pub use all_keep_signal::{
    delete_broadcast, is_broadcast_stale, read_broadcast, read_current_broadcast,
    signal_path as all_keep_signal_path, signals_dir as all_keep_signals_dir,
    write_broadcast_for_generation, AllKeepBroadcast, AllKeepError, ALL_KEEP_BROADCAST_STALE_SECS,
    ALL_KEEP_SCHEMA_VERSION, ALL_KEEP_SIGNAL_SUBDIR,
};
pub use all_stop_signal::{
    delete_stop_broadcast, is_stop_broadcast_stale, read_current_stop_broadcast,
    read_stop_broadcast, stop_signal_path as all_stop_signal_path,
    stop_signals_dir as all_stop_signals_dir, write_stop_broadcast,
    write_stop_broadcast_for_generation, write_stop_broadcast_signal, AllStopBroadcast,
    AllStopError, ALL_STOP_BROADCAST_STALE_SECS, ALL_STOP_SCHEMA_VERSION, ALL_STOP_SIGNAL_SUBDIR,
};
pub use analysis_lease::{AuditionAdmission, ANALYSIS_OWNER_NAME_MAX_BYTES, ANALYSIS_SLOT_COUNT};
pub use attack_perception::{
    AttackPerceptualFeatures, ATTACK_BIN_MICROS, ATTACK_BODY_BINS, ATTACK_HEAD_BINS,
    ATTACK_LEVEL_FLOOR_DBFS, ATTACK_MIN_BODY_BINS, ATTACK_SHAPE_LEAD_BINS, ATTACK_SHARPNESS_BINS,
};
pub use attack_runtime::{
    analyze_drum_attacks_interleaved_offline, analyze_drum_attacks_mono_offline,
    AttackDetailedEvent, AttackEvent, AttackEventShape, AttackHistory, AttackOdfFrame,
    AttackPairError, AttackPairEvent, AttackPairEventKind, AttackPairJoiner, AttackRuntime,
    AttackRuntimeStats, AttackWaveformPoint, ATTACK_EVENT_HISTORY_CAPACITY,
    ATTACK_ODF_HISTORY_CAPACITY, ATTACK_SHAPE_POINT_CAPACITY, ATTACK_WAVEFORM_HISTORY_CAPACITY,
};
pub use capture_clock::{
    AuxiliaryClockSamples, AuxiliaryClockSource, CaptureClockPoint, CaptureClockSource,
    PresentationLatencySamples, PresentationLatencySource,
};
pub use capture_contract::{CAPTURE_PRODUCER_READY_TIMEOUT, MAX_CAPTURE_PAIRS};
pub use capture_generation::{
    active_generation_path, archive_generation, archived_generation_path, current_generation_path,
    preparing_generation_path, publish_current_generation, read_active_generation,
    read_archived_generation, read_current_generation, read_preparing_generation,
    read_producer_authorized_generation, read_stop_target_generation, CaptureGeneration,
    CaptureGenerationError, CaptureGenerationMember, CaptureGenerationMemberIdentity,
    CAPTURE_GENERATION_ARCHIVE_SUBDIR, CAPTURE_GENERATION_CURRENT, CAPTURE_GENERATION_PREPARING,
    CAPTURE_GENERATION_SCHEMA, CAPTURE_GENERATION_SUBDIR, MAX_CAPTURE_GENERATION_MEMBERS,
};
pub use capture_generation_lifecycle::{
    generation_terminal_path, mark_generation_terminal, mark_generation_terminal_by_identity,
    read_generation_terminal, CaptureGenerationTerminal, GenerationLifecycleError,
    GenerationTerminalReason, GENERATION_TERMINAL_SCHEMA,
};
pub use capture_generation_tx::CaptureGenerationTransaction;
pub use channel_identity::{canonical_channel_role, display_name_snapshot};
pub use channel_layout::N_CHANNELS;
pub use cleanup::{clear_pair_label, exit_record_full, exit_record_preserve_pair};
pub use comparison_state::{ComparisonReason, ComparisonSnapshot, ComparisonState};
pub use delta::{DeltaMode, DeltaResult, DeltaSnapshot};
pub use engine::{MeasureEngine, SessionSummary};
pub use exclusion::{
    check_record_exclusion, check_record_exclusion_at, count_distinct_pairings,
    count_distinct_pairings_at, is_heartbeat_fresh, ExclusionResult, MAX_ACTIVE_PER_PROJECT,
    STALE_SECONDS,
};
pub use hardware::{HardwareComponents, Match};
pub use identity::{Identity, License};
pub use ingest_contract::{
    interleave_scratch_capacity_samples, max_generation_ingest_bytes,
    max_generation_known_pipeline_bytes, measure_chunk_capacity_samples,
    record_ring_capacity_samples, watch_ring_capacity_samples, CAPTURE_GENERATION_RSS_BUDGET_BYTES,
    MAX_AUDIO_BLOCK_FRAMES, RECORD_UNCONSUMED_BURST_BLOCKS,
};
pub use io_thread_post::{
    format_pair_label, serialize_post_json, spawn_io_thread_post, PairBindingGenerationFn,
    ReleasePairBindingIfCurrentFn, TriggerPairResolutionFn, TriggerStopResolutionFn,
};
pub use io_thread_pre::{serialize_pre_json, spawn_io_thread_pre};
pub use license::{
    can_enter_record, can_read_preset, can_write_plugin_data, load_license_safe, show_note_button,
    show_save_button, show_stop_record_button, LiveLicense, SENSE_RECORD_HINT, SENSE_UPSELL_URL,
};
pub use measure_thread::{
    live_window, pair_lock_active, spawn_measure_thread, stalled_signal_state, LivenessEvaluator,
};
pub use meter_clock::MeterClockStart;
pub use meter_delta_history::{
    MeterDeltaHistoryExchange, MeterHistoryTarget, METER_HISTORY_EXCHANGE_FILE,
    METER_HISTORY_EXCHANGE_POINTS, METER_HISTORY_EXCHANGE_SCHEMA,
};
pub use meter_history::{
    MeterHistoryAux, MeterHistoryEntry, MeterHistoryRange, MeterHistoryResolution,
    HISTORY_0_1_HZ_CAPACITY, HISTORY_10_HZ_CAPACITY, HISTORY_1_HZ_CAPACITY, METER_HISTORY_CHANNELS,
};
mod meter_session_public;
pub use meter_session_public::*;
pub use pair_claim_index::{
    inspect_manual_pair_selection, live_claim_owned_by_other, pair_claim_is_live,
    pair_claim_is_owned, pair_claim_owned_by_other_post, publish_pair_claim, read_pair_claim,
    release_pair_claim, release_pair_claim_for_engine_binding, ManualPairSelection, PairClaim,
    PublishPairClaimOutcome, PAIR_CLAIM_SCHEMA,
};
pub use pair_operation_group::{
    active_post_project_uuids_for_operation_group,
    enumerate_active_post_pair_candidates_for_operation_group,
    enumerate_live_post_pair_candidates_for_operation_group,
    enumerate_owned_post_pair_candidates_for_operation_group,
    enumerate_ready_post_pair_candidates_for_operation_group,
    live_post_project_uuids_for_operation_group,
};
pub use pair_ownership_lease::{pair_owner_instance_dir, PairOwnershipBinding, PairOwnershipLease};
pub use pair_status::{
    pair_status_for_post, pair_status_from_owned_binding,
    pair_status_from_owned_binding_with_intent, pair_status_or_last_known, paired_pre_instance_id,
    PairStatus,
};
pub use pairing_scope::{
    discover_pre_dirs_for_post_project, enumerate_active_pre_pair_candidates_for_post_project,
    enumerate_active_pre_pair_candidates_for_post_project_in_session,
    enumerate_live_pre_pair_choices_for_post_project_in_session, latch_selected_pre, read_pre_at,
    resolve_arm_target, resolve_arm_target_for_post_project,
    resolve_arm_target_for_post_project_in_session, resolve_published_pair_claim_for_arm,
    select_live_pre_pair_choice_by_instance_for_post_project_in_session, select_target_pre,
    select_target_pre_for_arm, select_target_pre_for_arm_for_post_project,
    select_target_pre_for_arm_for_post_project_in_session, select_target_pre_for_post_project,
    select_target_pre_for_post_project_in_session, LatchedPre, LatchedPreReadiness,
    LatchedPreState, SelectedPre,
};
pub use path_identity::{
    drain_path_events, guard_path_component, is_path_safe_component, materialize_observation_id,
    materialize_restore_field, normalize_restore_cell, surface_path_event, surface_path_event_for,
    take_path_event, MAX_COMPONENT_LEN,
};
pub use perceptual::{
    difference_post_minus_pre as perceptual_difference_post_minus_pre, PerceptualDifference,
    PerceptualError, PerceptualFrame, SharpnessContinuousAnalyzer, PERCEPTUAL_PRESENTATION_HZ,
    PERCEPTUAL_SCHEMA_VERSION,
};
pub use perceptual_difference_timeline::{
    PerceptualDifferenceTimeline, TimelinePushResult, PERCEPTUAL_DIFFERENCE_TIMELINE_CAPACITY,
};
pub use plugin_data::{
    append_annotation_to_latest, compact_wall_clock, verify_checksum, Annotation, AnnotationMark,
    BounceMarker, Frame, PluginDataFile, PluginDataWriter, PsbSnapshot, Role as PluginDataRole,
    Status as PluginDataStatus, WriterError as PluginDataWriterError, WriterPaths,
};
pub use post_candidates::{
    active_post_project_uuids_for_broadcast_scope, active_post_project_uuids_for_daw_session,
    broadcast_scope_ids_match, current_host_process_id, enumerate_active_post_pair_candidates,
    enumerate_active_post_pair_candidates_for_broadcast_scope,
    enumerate_active_post_pair_candidates_for_daw_session, enumerate_live_post_pair_candidates,
    enumerate_live_post_pair_candidates_for_broadcast_scope,
    host_scope_has_other_active_post_project, PostCandidate,
};
pub use pre_candidates::{
    enumerate_active_pre_pair_candidates, enumerate_live_pre_pair_choices,
    filter_candidates_by_name, pick_closest_pre, scan_pre_candidates, scan_pre_candidates_in,
    PostMetrics, PreCandidate,
};
pub use pre_discovery::{
    discover_active_pre_dir_for_pair, discover_active_pre_dirs, PostDiscoveryState,
    DISCOVERY_STALE_SECS,
};
pub use pre_pair_status::{pair_status_for_pre, PrePairStatusObserver};
pub use preset::{
    compute_preset_checksum, preset_dir, region_resolved, scan_valid_presets, verify_preset,
    PresetFile, Region as PresetRegion, VerifyError as PresetVerifyError, PRESET_SUBDIR,
};
pub use preset_dispatch::{
    dispatch_one as dispatch_preset_one, read_current_v2_preset, scan_any_presets,
    scan_latest_v2_preset, DispatchError as PresetDispatchError, PresetVariant,
};
pub use preset_v2::{
    compute_preset_v2_checksum, lookup_section_label, preset_dir_v2, scan_valid_presets_v2,
    verify_preset_v2, Card as PresetV2Card, PresetFileV2,
    SectionBoundary as PresetV2SectionBoundary, Summary as PresetV2Summary, VerifyErrorV2,
};
pub use record::{RecordState, RecordStateMachine, TransitionError};
pub use record_clock::{
    record_clock_bounds_for_record, record_window_for_buffer, record_window_for_buffer_with_bounds,
    record_window_for_record_capture, RecordClockBounds, RecordWindow,
};
pub use record_display::{RecordDisplaySnapshot, RecordDisplayStatus};
pub use record_expected::{
    claim_expected_metadata_for_session, expected_dir, expected_path,
    mark_expected_metadata_consumed, read_expected_metadata, write_expected_metadata,
    ExpectedMetadataError, ExpectedWavMetadata, EXPECTED_FILENAME, EXPECTED_SUBDIR,
};
pub use record_ingress::RecordIngress;
pub use record_mark::{
    enqueue_record_mark, enqueue_record_note, new_record_mark_queue, PendingRecordMark,
    RecordMarkError, RecordMarkQueue, RECORD_MARK_BASIS,
};
pub use record_signal::{
    delete_signal, is_timed_out, mark_acknowledged, mark_acknowledged_with_name_if_current,
    mark_released, mark_released_if_current, mark_released_with_reason,
    mark_released_with_reason_if_current, read_signal, read_target_signal, scan_signals_dir,
    signal_path, signals_dir, target_signal_path, write_pending,
    write_pending_claiming_expected_and_clock_for_generation, write_pending_with_expected,
    write_pending_with_expected_and_clock, write_signal, RecordSignal, ReleaseReason, SignalError,
    SignalStatus, ACK_TIMEOUT_SECONDS, RECORD_START_BARRIER_DELAY_MS, SIGNALS_SUBDIR,
    SIGNAL_FILENAME, TARGET_SIGNALS_SUBDIR,
};
pub use record_take::{
    new_record_take_tracker, RecordTakeBlock, RecordTakeSnapshot, RecordTakeTracker,
    RECORD_TAKE_SOURCE_RENDER_CLOCK,
};
pub use record_writer::{
    new_record_trace_queue, RecordTraceKind, RecordTraceQueue, RecordTraceSample,
};
pub use reference_gain::{analyze_reference_gain, ReferenceGainFacts, MINIMUM_PAIRED_BLOCKS};
pub use spectrum::{
    difference_post_minus_pre, AnalysisViewMode, SpectrumAnalyzer, SpectrumChannelMode,
    SpectrumDifference, SpectrumError, SpectrumFrame, SpectrumLayout, SPECTRUM_APPROXIMATE_CYCLES,
    SPECTRUM_BAND_COUNT, SPECTRUM_FFT_SIZE, SPECTRUM_FLOOR_DBFS, SPECTRUM_PRESENTATION_HZ,
    SPECTRUM_REFERENCE_SAMPLE_RATE, SPECTRUM_SCHEMA_VERSION, SPECTRUM_WINDOW_SIZE,
};
pub use spectrum_difference_timeline::{
    SpectrumDifferenceTimeline, SpectrumTimelineFrame, SpectrumTimelinePushResult,
    SPECTRUM_DIFFERENCE_TIMELINE_CAPACITY,
};
pub use spectrum_exchange::{
    AttackPairViewSnapshot, MidSideSpectrumViewSnapshot, SpectrumCoordinator, SpectrumTarget,
    SpectrumViewSnapshot, SpectrumViewStatus,
};
pub use spectrum_mid_side::MidSideSpectrumFrame;
pub use spectrum_runtime::{
    PerceptualHistory, SpectrumHistory, SpectrumRuntime, SpectrumRuntimeStats,
    PERCEPTUAL_HISTORY_CAPACITY, SPECTRUM_HISTORY_CAPACITY,
};
use std::sync::{
    atomic::{AtomicU64, AtomicUsize, Ordering},
    Arc, Mutex, OnceLock, RwLock,
};
pub use stereo_meter::{
    BalanceState, StereoMeter, StereoMeterSnapshot, STEREO_FIELD_BINS, STEREO_FIELD_SIZE,
};
pub use storage::{
    cleanup_legacy_v1, load_installation_id_safe, load_or_recover, read_identity, write_both,
    write_identity_atomic, CleanupReport, IdentityCache, LoadStatus, LoadedIdentity, PlatformKind,
    PlatformPaths, StorageError, StoragePaths, CLEANUP_V1_DONE_FILENAME, TEST_STORAGE_ROOT_ENV,
};
pub use trace_alignment::TraceContentAlignment;
pub use transient_layout::{TransientLayout, TransientOdfKind};
pub use transient_odf::{TransientCandidateAnalyzer, TransientOdfFrame};
pub use transient_superflux::{
    SuperFluxAnalyzer, SuperFluxChannelMode, SuperFluxConfig, SuperFluxFrame, SuperFluxLayout,
    SuperFluxRuntimeVerification, SUPERFLUX_ALGORITHM_VERSION, SUPERFLUX_DEFINITION_VERSION,
    SUPERFLUX_MAX_HZ, SUPERFLUX_MIN_HZ, SUPERFLUX_REFERENCE_HOP, SUPERFLUX_REFERENCE_RATE,
    SUPERFLUX_SUPPORTED_RATES,
};
pub use transient_superflux_reference::{
    build_superflux_reference_receipt, SuperFluxReferenceBandReduction,
    SuperFluxReferenceBinRounding, SuperFluxReferenceCombineProvenance, SuperFluxReferenceContract,
    SuperFluxReferenceDelta, SuperFluxReferenceId, SuperFluxReferenceLayoutStatus,
    SuperFluxReferenceMagnitudeCompression, SuperFluxReferenceReceipt,
    SuperFluxReferenceTraceStatus, SuperFluxReferenceUse, SuperFluxReferenceWindow,
    CPJKU_1_03_BIN_GOLDEN_SHA256, CPJKU_1_03_ONLINE, CPJKU_1_03_ONLINE_DEFINITION_SHA256,
    CPJKU_1_03_SOURCE_REVISION, CPJKU_1_03_SOURCE_SHA256, CPJKU_1_03_SOURCE_URL, PAPER_2013_ONLINE,
    PAPER_2013_ONLINE_DEFINITION_SHA256, PAPER_2013_SOURCE_SHA256, PAPER_2013_SOURCE_URL,
    SUPERFLUX_REFERENCE_CONTRACT_VERSION,
};
pub use watch_max::WatchMaxTracker;
pub use watch_playback_pass::{
    add_watch_ring_cursor_samples, advance_watch_playback_pass_id,
    publish_watch_playback_pass_boundary, reset_watch_ring_cursor,
    watch_playback_block_duration_secs, watch_playback_pass_should_start,
    watch_ring_cursor_samples_for_pass,
};
pub use watchdog::{spawn_watchdog, IoThreadHandle, RestartIoFn, WatchdogIo, WatchdogParams};
pub use watchdog_handoff::WatchProducerHandoff;
// ── B-027 段階 2: PRE/POST 共通の Name 正規化 ────────────────────────────
/// Name 入力値を正規化 (R-28 機能的沈黙)。最大 16 文字。
/// B-077: 非 ASCII（日本語等 UTF-8 印字可能文字）を **保持**する。実害のある文字＝
/// 制御文字（`char::is_control`: 0x00-0x1F / 0x7F-0x9F 等）のみ除去し、先頭末尾の
/// 空白を trim する。`/` `\` `:` `"` 等は保持する: name はファイルシステムパスに
/// 使われず（pre.json 内容 + editor 表示のみ / WriterPaths は instance_id で構築）、
/// JSON 出力は `serialize_pre_json` が serde で escape するため安全。
/// chunk restore 時 / GUI 入力時の両方で使う。違反値は無言で正規化し UI エラーは出さない。
/// 用途:
/// - PRE 側 `params.name` (B-023 段階 1)
/// - POST 側 `params.pair_pre_name` (B-027 段階 2)
///
/// pairing 照合は両側が本関数で同一正規化するため、UTF-8 name でも exact 一致で当たる。
/// hypha_pre / hypha_post の両 cdylib から共通参照する単一情報源。
pub fn sanitize_name(raw: &str) -> String {
    let cleaned: String = raw.chars().filter(|c| !c.is_control()).collect();
    cleaned.trim().chars().take(16).collect()
}
// ── 共有定数 ────────────────────────────────────────────────────────────────
/// Audio Thread → Measure Thread リングバッファの保持長（秒）。
///
/// Offline bounce は DAW が実時間より速く Audio Thread を進めるため、短い ring では
/// Measure Thread が追いつく前に overflow し、Record の sample count が WAV と一致しなくなる。
/// Audio Thread はブロックできないので、余裕のある SPSC 容量で clean Record を優先する。
pub const RING_BUFFER_SECONDS: usize = 30;
// ── プロセス単位識別子（B-020 / γ-3 chunk-persistent UUID 後）─────────────
//
// 履歴:
// - Phase 1.0: `PROJECT_HASH_PHASE1="default"` 固定値で全インスタンス共有 →
//   複数 Bus / 複数プロジェクトで衝突（致命級 A-3 / A-2）
// - A-3 中間策: プロセス単位 OnceLock<String> で起動時 1 度だけ生成 →
//   DAW 再起動で path が変わるためバウンス再計測の比較が困難
// - B-020 / γ-3 (本実装): nih-plug `#[persist = "project_uuid"]` でプロジェクト
//   chunk に UUID を保存。再オープンで同一値が復元され、PRE/POST が共有する
//
// 値は `OnceLock<Arc<RwLock<String>>>` セルにキャッシュされ、Plugin の
// `initialize()` から chunk-persist 値で `set_project_uuid()` / `set_daw_session_id()`
// により更新される。ファイル階層は `plugin_data/{project_uuid}/{instance_id}/{pre|post}/`
// で区切られる（bus 概念は path から削除済）。
fn project_uuid_cell() -> &'static Arc<RwLock<String>> {
    static CELL: OnceLock<Arc<RwLock<String>>> = OnceLock::new();
    CELL.get_or_init(|| Arc::new(RwLock::new(String::new())))
}
fn daw_session_id_cell() -> &'static Arc<RwLock<String>> {
    static CELL: OnceLock<Arc<RwLock<String>>> = OnceLock::new();
    CELL.get_or_init(|| Arc::new(RwLock::new(String::new())))
}
/// 新規 project_uuid を生成する（UUID v4 の文字列形式）。
///
/// chunk-persist 機構に保存される値の初期値として使用。Plugin が
/// `Default::default()` で `RwLock<String>` field を初期化する際の
/// fallback。プロジェクト保存後は chunk-persist 値が常に優先される。
pub fn generate_project_hash() -> String {
    uuid::Uuid::new_v4().to_string()
}
/// プロセス単位 `project_uuid` の現在値を読み取る。
///
/// セル空のときは lazy fallback で生成 UUID を返す（テスト・diagnostics 用途）。
/// 通常運用では Plugin の `initialize()` が `set_project_uuid()` で
/// chunk-persist 値をセットした直後に呼ばれる。
///
/// 関数名は backward compat のため `process_project_hash` のまま。値の
/// セマンティクスは「chunk-persistent project UUID」へ変わった。
pub fn process_project_hash() -> String {
    let cell = project_uuid_cell();
    let current = cell.read().map(|g| g.clone()).unwrap_or_default();
    if current.is_empty() {
        let fresh = generate_project_hash();
        if let Ok(mut g) = cell.write() {
            if g.is_empty() {
                *g = fresh.clone();
            }
            g.clone()
        } else {
            fresh
        }
    } else {
        current
    }
}
/// プロセス単位 `project_uuid` セルを上書きする（chunk-persist 値の反映用）。
///
/// Plugin の `initialize()` が `params.project_uuid`（`#[persist = "project_uuid"]`）
/// から取得した値で本関数を呼ぶ想定。空文字列を渡してもセルを空にする
/// （次回 `process_project_hash()` 呼び出しで lazy fallback が走る）。
pub fn set_project_uuid(uuid: String) {
    if let Ok(mut g) = project_uuid_cell().write() {
        *g = uuid;
    }
}
/// セル現在値を peek する（lazy fallback なし）。
///
/// `process_project_hash` と異なり、セルが空（誰も `set_project_uuid` を
/// 呼んでいない状態）であれば空文字列を返す。POST 側の
/// `sync_project_uuid_from_pre` で「PRE が既に値をセットしたか」を判定する
/// のに使う。lazy fallback されると POST 自身が cell を初期化してしまい、
/// PRE 後発時に上書きされる race の起点になるため、明示的に区別する。
pub fn peek_project_uuid() -> String {
    project_uuid_cell()
        .read()
        .map(|g| g.clone())
        .unwrap_or_default()
}

/// プロセス単位 `daw_session_id` の現在値を読み取る。
///
/// B-020 以降は `#[persist = "daw_session_uuid"]` で chunk に保存される
/// 値が `set_daw_session_id()` 経由でセルに反映される。`record_signal.json`
/// の content に同梱されるが、PRE 側 ack filter には使わない。AU/VST3 や別
/// cdylib 境界で PRE/POST の static cell が一致しないため、record_signal の
/// 正本は永続 `target_pre_instance_id` 一致に寄せる。
pub fn daw_session_id() -> String {
    let cell = daw_session_id_cell();
    let current = cell.read().map(|g| g.clone()).unwrap_or_default();
    if current.is_empty() {
        let fresh = uuid::Uuid::new_v4().to_string();
        if let Ok(mut g) = cell.write() {
            if g.is_empty() {
                *g = fresh.clone();
            }
            g.clone()
        } else {
            fresh
        }
    } else {
        current
    }
}

/// プロセス単位 `daw_session_id` セルを上書きする（chunk-persist 値の反映用）。
pub fn set_daw_session_id(uuid: String) {
    if let Ok(mut g) = daw_session_id_cell().write() {
        *g = uuid;
    }
}

// ── B-110: 共有 identity セルの本番リセット（番人裁定 a / grace なし）─────────
//
// 問題: 1 つの DAW プロセスが複数プロジェクトを順次開くと、上記 `OnceLock` セルが
// 前プロジェクトの project_uuid / daw_session_id を保持し続け、新プロジェクトが
// 古い棚へ書く leak（全インスタンス破棄後も stale 値が残る / refcount・clear 不在）。
//
// 解: live インスタンス数の refcount を持ち、最後の 1 個が消えた（refcount 0）瞬間に
// 共有セルを clear する。次プロジェクトの最初のインスタンスが通常の seed 規則
// （egui: initialize の set_project_uuid / FFI: enable の first-wins resolve）で
// 新しい値を入れ直す。番人裁定 a = grace なし: 全削除→即追加は新 UUID を seed する。
//
// A-1 判定（otool -L / crate-type 実測）: kirin_measure は rlib（静的リンク）で、
// PRE/POST × egui/JUCE の各バンドルが自前の static コピーを持つ（**per-binary**）。
// したがって refcount もセルも per-binary。各バイナリは自分の leak を自分で解消し、
// 横断整合は既存の filesystem 経路（/tmp・plugin_data）が担う（ZSA / 意味論は同一）。
//
// clear が live io_thread の読みと競合しない理由（A-3 実測）:
// - egui PRE io_thread は `project_hash: String`（spawn 時 snapshot）を持つ＝セル非参照。
// - egui POST io_thread はインスタンス固有の `Arc<RwLock<String>>` field を読む＝global 非参照。
// - FFI POST io_thread は role-scoped セルの Arc clone を読むが、`Drop` が io_thread を
//   **join した後**に detach するため、refcount 0 時には生存 io_thread が無い。
// セル handle（`Arc<RwLock<String>>`）は io_thread の live-read 契約のため不変に保ち、
// 「clear」は内側 `String` を空にする（空 = 未 seed は既存 lazy-fallback 規約と一致）。

/// 共有 identity セルの本番リセットを駆動する refcount + lock。
///
/// `attach`（インスタンス生成）/`detach`（破棄）は **非 RT 経路**専用（create/Default・
/// destroy/Drop）。`detach` が refcount 0 へ遷移したときだけ、渡された `clear` を **lock 下**で
/// 実行する。lock は attach の +1 と detach の −1+clear を直列化し、「破棄→0→clear」と
/// 「生成→seed」のレースで新 seed が消える事故を防ぐ（B-3）。`processBlock` には一切持ち込まない。
///
/// `clear` closure に共有セルへの参照を閉じ込めることで、global static を触らずに単体テスト
/// できる（B-106 `resolve_shared_id` と同方針）。
struct IdentityLifecycle {
    refcount: AtomicUsize,
    lock: Mutex<()>,
}

impl IdentityLifecycle {
    const fn new() -> Self {
        Self {
            refcount: AtomicUsize::new(0),
            lock: Mutex::new(()),
        }
    }

    /// インスタンス生成。refcount を +1 し、遷移後の値を返す。
    fn attach(&self) -> usize {
        let _guard = self.lock.lock().unwrap_or_else(|e| e.into_inner());
        self.refcount.fetch_add(1, Ordering::SeqCst) + 1
    }

    /// インスタンス破棄。refcount を −1 し、0 到達時のみ `clear` を lock 下で実行する。
    /// 既に 0 のときは何もしない（過剰 destroy の underflow 防御 / 再 clear なし）。遷移後の値を返す。
    fn detach<F: FnOnce()>(&self, clear: F) -> usize {
        let _guard = self.lock.lock().unwrap_or_else(|e| e.into_inner());
        let prev = self.refcount.load(Ordering::SeqCst);
        if prev == 0 {
            return 0;
        }
        let now = prev - 1;
        self.refcount.store(now, Ordering::SeqCst);
        if now == 0 {
            clear();
        }
        now
    }

    fn count(&self) -> usize {
        self.refcount.load(Ordering::SeqCst)
    }
}

static IDENTITY_LIFECYCLE: IdentityLifecycle = IdentityLifecycle::new();

/// project_uuid / daw_session_id セルを空に戻す（内側 `String` を clear）。
///
/// セル handle（`Arc<RwLock<String>>`）は不変のまま中身だけ空にするため、io_thread の Arc clone
/// live-read 契約を壊さない。空セルは次 seed で `set_project_uuid` / first-wins resolve / lazy
/// 生成のいずれかにより埋め直される。
pub fn clear_shared_identity_cells() {
    if let Ok(mut g) = project_uuid_cell().write() {
        g.clear();
    }
    if let Ok(mut g) = daw_session_id_cell().write() {
        g.clear();
    }
}

/// プラグインインスタンス生成時に呼ぶ（refcount +1）。create / `Default` フックから。
/// `enable` には置かない（冪等 early-return で増減が崩れるため / A-3）。
pub fn identity_instance_attach() {
    IDENTITY_LIFECYCLE.attach();
}

/// プラグインインスタンス破棄時に呼ぶ（refcount −1）。destroy / `Drop` フックから、
/// かつ当該インスタンスの io/measure thread 停止（FFI は join）後に呼ぶこと。
///
/// refcount 0 到達時に kirin_measure 共有セル（project_uuid / daw_session_id）を clear し、
/// 続けて `clear_extra`（呼び出し側バイナリ固有のセル clear。FFI の role-scoped 4 セル等。
/// egui は追加セルが無いので no-op closure）を **同一 lock 下**で実行する。
pub fn identity_instance_detach<F: FnOnce()>(clear_extra: F) {
    IDENTITY_LIFECYCLE.detach(|| {
        clear_shared_identity_cells();
        clear_extra();
    });
}

/// 現在の live インスタンス refcount（テスト・diagnostics 用）。
pub fn identity_refcount() -> usize {
    IDENTITY_LIFECYCLE.count()
}

/// プロセス起動後 1 回だけ旧構造（`default/MIX/`）の cleanup を実行する。
///
/// `Plugin::default()` から呼び出す想定。OnceLock で 1 度きりの実行を保証。
/// 既に `.cleanup_v1_done` flag が立っていれば中身はノーオペ（再 cleanup なし）。
pub fn ensure_legacy_cleanup_done() {
    static DONE: OnceLock<()> = OnceLock::new();
    DONE.get_or_init(|| {
        if let Ok(paths) = storage::StoragePaths::default_platform() {
            let report = storage::cleanup_legacy_v1(&paths);
            log::info!(
                "[startup] cleanup_v1: ran={} removed={} errors={}",
                report.ran,
                report.removed,
                report.errors
            );
        }
    });
}

// ── SignalState（advisor_signal_state_spec SS-1）──────────────────────────

/// Audio Thread が宣言する信号状態。パイプライン全体がこの値に従う。
///
/// - Audio Thread が毎 `process()` で状態と世代を同じ原子へ書き込む（ロックフリー）
/// - Measure Thread が毎サイクル先頭で読み取り、Watch は Active 以外なら compute() スキップ
/// - Record 中は RecordStateMachine / capture clock が admission を所有し、無音も継続計測
/// - IO Thread が JSON に `"signal_state"` として出力
#[repr(u8)]
#[derive(Clone, Copy, PartialEq, Eq, Debug)]
pub enum SignalState {
    /// 信号あり・バイパスなし → 計測する
    Active = 0,
    /// DAW バイパス中 → 計測しない
    Bypassed = 1,
    /// transport 停止 or バッファ全ゼロ → 計測しない
    Inactive = 2,
}

impl SignalState {
    /// 低位2 bitの値から変換。未知の値は `Inactive`（安全側に倒す）。
    pub fn from_u8(v: u8) -> Self {
        match v {
            0 => Self::Active,
            1 => Self::Bypassed,
            _ => Self::Inactive,
        }
    }

    /// JSON 出力用の文字列。
    pub fn as_str(self) -> &'static str {
        match self {
            Self::Active => "active",
            Self::Bypassed => "bypassed",
            Self::Inactive => "inactive",
        }
    }
}

/// The physical signal bits and their single audio publisher's sequence share
/// one ownership word. A non-audio classifier can never match a later
/// same-value audio publication by accident. No layout change crosses the C ABI.
pub struct SignalStateWord(AtomicU64);

impl SignalStateWord {
    const STATE_MASK: u64 = 3;

    pub const fn new(state: SignalState) -> Self {
        Self(AtomicU64::new(state as u64))
    }

    pub(crate) fn snapshot(&self) -> u64 {
        self.0.load(Ordering::Acquire)
    }

    pub(crate) fn state_of(word: u64) -> SignalState {
        SignalState::from_u8((word & Self::STATE_MASK) as u8)
    }

    pub(crate) fn set_if_unchanged(&self, expected: u64, replacement: u64) -> bool {
        self.0
            .compare_exchange(expected, replacement, Ordering::AcqRel, Ordering::Acquire)
            .is_ok()
    }

    pub(crate) fn with_classification(word: u64, state: SignalState) -> u64 {
        (word & !Self::STATE_MASK) | state as u64
    }
}

pub fn load_signal_state(atom: &SignalStateWord) -> SignalState {
    SignalStateWord::state_of(atom.snapshot())
}

/// The Audio Thread is the only explicit publisher for this instance. The
/// non-audio classifiers never mutate the sequence, so this is exactly one
/// load and one store (no retries, lock, or timing service on the callback).
pub fn store_signal_state(atom: &SignalStateWord, state: SignalState) {
    let old = atom.0.load(Ordering::Relaxed);
    let next_owner = (old & !SignalStateWord::STATE_MASK).wrapping_add(4);
    atom.0.store(next_owner | state as u64, Ordering::Release);
}

// ── 計測結果型 ───────────────────────────────────────────────────────────────

/// Perceptual Spectral Balance 要約（low / mid / high）。
///
/// Kirin-original metric。
///
/// - low  : Bark 1–8   ISO 532-1 specific loudness 由来 [dB]   (~20 Hz–920 Hz)
/// - mid  : Bark 9–16  ISO 532-1 specific loudness 由来 [dB]   (~920 Hz–3400 Hz)
/// - high : Bark 21–24 + 15.5k–20kHz **FFT エネルギー由来** [dB] (5800 Hz–20000 Hz)
///
/// **重要**: high の意味論は C-3 で変更された。旧仕様 (Bark 17–20 specific loudness)
/// は廃止し、並存させない。high のみ FFT power → 10·log10 で dB 化しているため、
/// low/mid (sone/Bark 由来) と数値の order が異なる場合がある。
/// 比較・加算する際は単位が異なることに注意。
///
/// ISO 532-1 由来のフィールド (n_prime[20] / psb_bark[20] / sharpness / n_prime_total)
/// は引き続き Bark 1–20 specific loudness ベースで C-3 では変更されない。
#[derive(Debug, Clone, Default)]
pub struct PsbSummary {
    /// Bark 1–8 specific loudness sum (sone/Bark) → dB
    pub low: f64,
    /// Bark 9–16 specific loudness sum (sone/Bark) → dB
    pub mid: f64,
    /// Bark 21–24 + 15.5k–20kHz FFT energy (linear power) → dB
    pub high: f64,
}

mod measure_result;
pub use measure_result::MeasureResult;
#[cfg(test)]
#[path = "identity_reset_tests.rs"]
mod b110_identity_reset_tests;
