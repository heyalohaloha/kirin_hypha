//! Public measurement API re-exports, preserving the crate-root paths.
pub use crate::absolute_timeline::{
    AbsoluteContinuousAnalyzer, AbsoluteError, AbsoluteFrame, AbsoluteTimeline,
    ABSOLUTE_PRESENTATION_HZ, ABSOLUTE_SCHEMA_VERSION, ABSOLUTE_TIMELINE_CAPACITY,
};
pub use crate::all_keep_signal::{
    delete_broadcast, is_broadcast_stale, read_broadcast, read_current_broadcast,
    signal_path as all_keep_signal_path, signals_dir as all_keep_signals_dir,
    write_broadcast_for_generation, AllKeepBroadcast, AllKeepError, ALL_KEEP_BROADCAST_STALE_SECS,
    ALL_KEEP_SCHEMA_VERSION, ALL_KEEP_SIGNAL_SUBDIR, NEW_KEEP_STARTS_ENABLED,
};
pub use crate::all_stop_signal::{
    delete_stop_broadcast, is_stop_broadcast_stale, read_current_stop_broadcast,
    read_stop_broadcast, stop_signal_path as all_stop_signal_path,
    stop_signals_dir as all_stop_signals_dir, write_stop_broadcast,
    write_stop_broadcast_for_generation, write_stop_broadcast_signal, AllStopBroadcast,
    AllStopError, ALL_STOP_BROADCAST_STALE_SECS, ALL_STOP_SCHEMA_VERSION, ALL_STOP_SIGNAL_SUBDIR,
};
pub use crate::analysis_lease::{
    AuditionAdmission, ANALYSIS_OWNER_NAME_MAX_BYTES, ANALYSIS_SLOT_COUNT,
};
pub use crate::attack_perception::{
    AttackPerceptualFeatures, ATTACK_BIN_MICROS, ATTACK_BODY_BINS, ATTACK_HEAD_BINS,
    ATTACK_LEVEL_FLOOR_DBFS, ATTACK_MIN_BODY_BINS, ATTACK_SHAPE_LEAD_BINS, ATTACK_SHARPNESS_BINS,
};
pub use crate::attack_runtime::{
    analyze_drum_attacks_interleaved_offline, analyze_drum_attacks_mono_offline,
    AttackDetailedEvent, AttackEvent, AttackEventShape, AttackHistory, AttackOdfFrame,
    AttackPairError, AttackPairEvent, AttackPairEventKind, AttackPairJoiner, AttackRuntime,
    AttackRuntimeStats, AttackWaveformPoint, ATTACK_EVENT_HISTORY_CAPACITY,
    ATTACK_ODF_HISTORY_CAPACITY, ATTACK_SHAPE_POINT_CAPACITY, ATTACK_WAVEFORM_HISTORY_CAPACITY,
};
pub use crate::capture_clock::{
    AuxiliaryClockSamples, AuxiliaryClockSource, CaptureClockPoint, CaptureClockSource,
    PresentationLatencySamples, PresentationLatencySource,
};
pub use crate::capture_contract::{CAPTURE_PRODUCER_READY_TIMEOUT, MAX_CAPTURE_PAIRS};
pub use crate::capture_generation::{
    active_generation_path, archive_generation, archived_generation_path, current_generation_path,
    preparing_generation_path, publish_current_generation, read_active_generation,
    read_archived_generation, read_current_generation, read_preparing_generation,
    read_producer_authorized_generation, read_stop_target_generation, CaptureGeneration,
    CaptureGenerationError, CaptureGenerationMember, CaptureGenerationMemberIdentity,
    CAPTURE_GENERATION_ARCHIVE_SUBDIR, CAPTURE_GENERATION_CURRENT, CAPTURE_GENERATION_PREPARING,
    CAPTURE_GENERATION_SCHEMA, CAPTURE_GENERATION_SUBDIR, MAX_CAPTURE_GENERATION_MEMBERS,
};
pub use crate::capture_generation_lifecycle::{
    generation_terminal_path, mark_generation_terminal, mark_generation_terminal_by_identity,
    read_generation_terminal, CaptureGenerationTerminal, GenerationLifecycleError,
    GenerationTerminalReason, GENERATION_TERMINAL_SCHEMA,
};
pub use crate::capture_generation_tx::CaptureGenerationTransaction;
pub use crate::channel_identity::{canonical_channel_role, display_name_snapshot};
pub use crate::channel_layout::N_CHANNELS;
pub use crate::cleanup::{clear_pair_label, exit_record_full, exit_record_preserve_pair};
pub use crate::comparison_state::{ComparisonReason, ComparisonSnapshot, ComparisonState};
pub use crate::delta::{DeltaMode, DeltaResult, DeltaSnapshot};
pub use crate::engine::{MeasureEngine, SessionSummary};
pub use crate::exclusion::{
    check_record_exclusion, check_record_exclusion_at, count_distinct_pairings,
    count_distinct_pairings_at, is_heartbeat_fresh, ExclusionResult, MAX_ACTIVE_PER_PROJECT,
    STALE_SECONDS,
};
pub use crate::hardware::{HardwareComponents, Match};
pub use crate::identity::{Identity, License};
pub use crate::ingest_contract::{
    interleave_scratch_capacity_samples, max_generation_ingest_bytes,
    max_generation_known_pipeline_bytes, measure_chunk_capacity_samples,
    record_ring_capacity_samples, watch_ring_capacity_samples, CAPTURE_GENERATION_RSS_BUDGET_BYTES,
    MAX_AUDIO_BLOCK_FRAMES, RECORD_UNCONSUMED_BURST_BLOCKS,
};
pub use crate::io_thread_post::{
    format_pair_label, serialize_post_json, spawn_io_thread_post, PairBindingGenerationFn,
    ReleasePairBindingIfCurrentFn, TriggerPairResolutionFn, TriggerStopResolutionFn,
};
pub use crate::io_thread_pre::{serialize_pre_json, spawn_io_thread_pre};
pub use crate::license::{
    can_enter_record, can_read_preset, can_write_plugin_data, load_license_safe, show_note_button,
    show_save_button, show_stop_record_button, LiveLicense, SENSE_RECORD_HINT, SENSE_UPSELL_URL,
};
pub use crate::measure_thread::{
    live_window, pair_lock_active, spawn_measure_thread, stalled_signal_state, LivenessEvaluator,
};
pub use crate::meter_clock::MeterClockStart;
pub use crate::meter_delta_history::{
    MeterDeltaHistoryExchange, MeterHistoryTarget, METER_HISTORY_EXCHANGE_FILE,
    METER_HISTORY_EXCHANGE_POINTS, METER_HISTORY_EXCHANGE_SCHEMA,
};
pub use crate::meter_history::{
    MeterHistoryAux, MeterHistoryEntry, MeterHistoryRange, MeterHistoryResolution,
    HISTORY_0_1_HZ_CAPACITY, HISTORY_10_HZ_CAPACITY, HISTORY_1_HZ_CAPACITY, METER_HISTORY_CHANNELS,
};
pub use crate::meter_session_public::*;
pub use crate::pair_claim_index::{
    inspect_manual_pair_selection, live_claim_owned_by_other, pair_claim_is_live,
    pair_claim_is_owned, pair_claim_owned_by_other_post, publish_pair_claim, read_pair_claim,
    release_pair_claim, release_pair_claim_for_engine_binding, ManualPairSelection, PairClaim,
    PublishPairClaimOutcome, PAIR_CLAIM_SCHEMA,
};
pub use crate::pair_operation_group::{
    active_post_project_uuids_for_operation_group,
    enumerate_active_post_pair_candidates_for_operation_group,
    enumerate_live_post_pair_candidates_for_operation_group,
    enumerate_owned_post_pair_candidates_for_operation_group,
    enumerate_ready_post_pair_candidates_for_operation_group,
    live_post_project_uuids_for_operation_group,
};
pub use crate::pair_ownership_lease::{
    pair_owner_instance_dir, PairOwnershipBinding, PairOwnershipLease,
};
pub use crate::pair_status::{
    pair_status_for_post, pair_status_from_owned_binding,
    pair_status_from_owned_binding_with_intent, pair_status_or_last_known, paired_pre_instance_id,
    PairStatus,
};
pub use crate::pairing_scope::{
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
pub use crate::path_identity::{
    drain_path_events, guard_path_component, is_path_safe_component, materialize_observation_id,
    materialize_restore_field, normalize_restore_cell, surface_path_event, surface_path_event_for,
    take_path_event, MAX_COMPONENT_LEN,
};
pub use crate::perceptual::{
    difference_post_minus_pre as perceptual_difference_post_minus_pre, PerceptualDifference,
    PerceptualError, PerceptualFrame, SharpnessContinuousAnalyzer, PERCEPTUAL_PRESENTATION_HZ,
    PERCEPTUAL_SCHEMA_VERSION,
};
pub use crate::perceptual_difference_timeline::{
    PerceptualDifferenceTimeline, TimelinePushResult, PERCEPTUAL_DIFFERENCE_TIMELINE_CAPACITY,
};
pub use crate::plugin_data::{
    append_annotation_to_latest, compact_wall_clock, verify_checksum, Annotation, AnnotationMark,
    BounceMarker, Frame, PluginDataFile, PluginDataWriter, PsbSnapshot, Role as PluginDataRole,
    Status as PluginDataStatus, WriterError as PluginDataWriterError, WriterPaths,
};
pub use crate::post_candidates::{
    active_post_project_uuids_for_broadcast_scope, active_post_project_uuids_for_daw_session,
    broadcast_scope_ids_match, current_host_process_id, enumerate_active_post_pair_candidates,
    enumerate_active_post_pair_candidates_for_broadcast_scope,
    enumerate_active_post_pair_candidates_for_daw_session, enumerate_live_post_pair_candidates,
    enumerate_live_post_pair_candidates_for_broadcast_scope,
    host_scope_has_other_active_post_project, PostCandidate,
};
pub use crate::pre_candidates::{
    enumerate_active_pre_pair_candidates, enumerate_live_pre_pair_choices,
    filter_candidates_by_name, pick_closest_pre, scan_pre_candidates, scan_pre_candidates_in,
    PostMetrics, PreCandidate,
};
pub use crate::pre_discovery::{
    discover_active_pre_dir_for_pair, discover_active_pre_dirs, PostDiscoveryState,
    DISCOVERY_STALE_SECS,
};
pub use crate::pre_pair_status::{pair_status_for_pre, PrePairStatusObserver};
pub use crate::preset::{
    compute_preset_checksum, preset_dir, region_resolved, scan_valid_presets, verify_preset,
    PresetFile, Region as PresetRegion, VerifyError as PresetVerifyError, PRESET_SUBDIR,
};
pub use crate::preset_dispatch::{
    dispatch_one as dispatch_preset_one, read_current_v2_preset, scan_any_presets,
    scan_latest_v2_preset, DispatchError as PresetDispatchError, PresetVariant,
};
pub use crate::preset_v2::{
    compute_preset_v2_checksum, lookup_section_label, preset_dir_v2, scan_valid_presets_v2,
    verify_preset_v2, Card as PresetV2Card, PresetFileV2,
    SectionBoundary as PresetV2SectionBoundary, Summary as PresetV2Summary, VerifyErrorV2,
};
pub use crate::record::{RecordState, RecordStateMachine, TransitionError};
pub use crate::record_clock::{
    record_clock_bounds_for_record, record_window_for_buffer, record_window_for_buffer_with_bounds,
    record_window_for_record_capture, RecordClockBounds, RecordWindow,
};
pub use crate::record_display::{RecordDisplaySnapshot, RecordDisplayStatus};
pub use crate::record_expected::{
    claim_expected_metadata_for_session, expected_dir, expected_path,
    mark_expected_metadata_consumed, read_expected_metadata, write_expected_metadata,
    ExpectedMetadataError, ExpectedWavMetadata, EXPECTED_FILENAME, EXPECTED_SUBDIR,
};
pub use crate::record_ingress::RecordIngress;
pub use crate::record_mark::{
    enqueue_record_mark, enqueue_record_note, new_record_mark_queue, PendingRecordMark,
    RecordMarkError, RecordMarkQueue, RECORD_MARK_BASIS,
};
pub use crate::record_signal::{
    delete_signal, is_timed_out, mark_acknowledged, mark_acknowledged_with_name_if_current,
    mark_released, mark_released_if_current, mark_released_with_reason,
    mark_released_with_reason_if_current, read_signal, read_target_signal, scan_signals_dir,
    signal_path, signals_dir, target_signal_path, write_pending,
    write_pending_claiming_expected_and_clock_for_generation, write_pending_with_expected,
    write_pending_with_expected_and_clock, write_signal, RecordSignal, ReleaseReason, SignalError,
    SignalStatus, ACK_TIMEOUT_SECONDS, RECORD_START_BARRIER_DELAY_MS, SIGNALS_SUBDIR,
    SIGNAL_FILENAME, TARGET_SIGNALS_SUBDIR,
};
pub use crate::record_take::{
    new_record_take_tracker, RecordTakeBlock, RecordTakeSnapshot, RecordTakeTracker,
    RECORD_TAKE_SOURCE_RENDER_CLOCK,
};
pub use crate::record_writer::{
    new_record_trace_queue, RecordTraceKind, RecordTraceQueue, RecordTraceSample,
};
pub use crate::reference_gain::{
    analyze_reference_gain, ReferenceGainFacts, MINIMUM_PAIRED_BLOCKS,
};
pub use crate::spectrum::{
    difference_post_minus_pre, AnalysisViewMode, SpectrumAnalyzer, SpectrumChannelMode,
    SpectrumDifference, SpectrumError, SpectrumFrame, SpectrumLayout, SPECTRUM_APPROXIMATE_CYCLES,
    SPECTRUM_BAND_COUNT, SPECTRUM_FFT_SIZE, SPECTRUM_FLOOR_DBFS, SPECTRUM_PRESENTATION_HZ,
    SPECTRUM_REFERENCE_SAMPLE_RATE, SPECTRUM_SCHEMA_VERSION, SPECTRUM_WINDOW_SIZE,
};
pub use crate::spectrum_difference_timeline::{
    SpectrumDifferenceTimeline, SpectrumTimelineFrame, SpectrumTimelinePushResult,
    SPECTRUM_DIFFERENCE_TIMELINE_CAPACITY,
};
pub use crate::spectrum_exchange::{
    AttackPairViewSnapshot, MidSideSpectrumViewSnapshot, SpectrumCoordinator, SpectrumTarget,
    SpectrumViewSnapshot, SpectrumViewStatus,
};
pub use crate::spectrum_mid_side::MidSideSpectrumFrame;
pub use crate::spectrum_runtime::{
    PerceptualHistory, SpectrumHistory, SpectrumRuntime, SpectrumRuntimeStats,
    PERCEPTUAL_HISTORY_CAPACITY, SPECTRUM_HISTORY_CAPACITY,
};
pub use crate::stereo_meter::{
    BalanceState, StereoMeter, StereoMeterSnapshot, STEREO_FIELD_BINS, STEREO_FIELD_SIZE,
};
pub use crate::storage::{
    cleanup_legacy_v1, load_installation_id_safe, load_or_recover, read_identity, write_both,
    write_identity_atomic, CleanupReport, IdentityCache, LoadStatus, LoadedIdentity, PlatformKind,
    PlatformPaths, StorageError, StoragePaths, CLEANUP_V1_DONE_FILENAME, TEST_STORAGE_ROOT_ENV,
};
pub use crate::trace_alignment::TraceContentAlignment;
pub use crate::transient_layout::{TransientLayout, TransientOdfKind};
pub use crate::transient_odf::{TransientCandidateAnalyzer, TransientOdfFrame};
pub use crate::transient_superflux::{
    SuperFluxAnalyzer, SuperFluxChannelMode, SuperFluxConfig, SuperFluxFrame, SuperFluxLayout,
    SuperFluxRuntimeVerification, SUPERFLUX_ALGORITHM_VERSION, SUPERFLUX_DEFINITION_VERSION,
    SUPERFLUX_MAX_HZ, SUPERFLUX_MIN_HZ, SUPERFLUX_REFERENCE_HOP, SUPERFLUX_REFERENCE_RATE,
    SUPERFLUX_SUPPORTED_RATES,
};
pub use crate::transient_superflux_reference::{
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
pub use crate::watch_max::WatchMaxTracker;
pub use crate::watch_playback_pass::{
    add_watch_ring_cursor_samples, advance_watch_playback_pass_id,
    publish_watch_playback_pass_boundary, reset_watch_ring_cursor,
    watch_playback_block_duration_secs, watch_playback_pass_should_start,
    watch_ring_cursor_samples_for_pass,
};
pub use crate::watchdog::{
    spawn_watchdog, IoThreadHandle, RestartIoFn, WatchdogIo, WatchdogParams,
};
pub use crate::watchdog_handoff::WatchProducerHandoff;
