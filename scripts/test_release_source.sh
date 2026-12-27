#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
export CMAKE_BUILD_PARALLEL_LEVEL="${CMAKE_BUILD_PARALLEL_LEVEL:-2}"
export CARGO_BUILD_JOBS="${CARGO_BUILD_JOBS:-2}"

# The local entry and CI dispatch the same phase functions, with no duplicated command lists.
RELEASE_PHASES=(checks rust ffi native1 native2 native3 native4)
PHASE=all
PLAN=false
while [[ $# -gt 0 ]]; do
  case "$1" in
    --phase) PHASE="${2:?--phase needs a name}"; shift 2 ;;
    --plan) PLAN=true; shift ;;
    --list-phases) printf '%s\n' "${RELEASE_PHASES[@]}"; exit 0 ;;
    *) echo "unknown release-source argument: $1" >&2; exit 2 ;;
  esac
done
case "$PHASE" in all|checks|rust|ffi|native|native1|native2|native3|native4) ;; *) echo "unknown release-source phase: $PHASE" >&2; exit 2 ;; esac

# An executable must be visible to this invocation, not just the login shell.
# Plans describe commands and do not require the tools to be installed.
if [[ "$PLAN" == false ]]; then
  release_missing=()
  release_check_tool() { command -v "$1" >/dev/null 2>&1 || release_missing+=("$1"); }
  release_check_tool cmake  # The existing finalizer also invokes it.
  release_check_tool cargo
  case "$PHASE" in all|native|native[1234]) release_check_tool ctest ;; esac
  case "$PHASE" in all|checks|native|native[1234]) release_check_tool node ;; esac
  case "$PHASE" in all|checks) release_check_tool "${CXX:-c++}" ;; esac
  if (( ${#release_missing[@]} )); then
    printf 'release-source phase %s: required tool(s) missing from PATH: %s\n' "$PHASE" "${release_missing[*]}" >&2
    exit 127
  fi
fi

UI_CONTRACT_BIN="${TMPDIR:-/tmp}/kirin-hypha-ui-contract-$$"
OBSERVATORY_CONTRACT_BIN="${TMPDIR:-/tmp}/kirin-hypha-observatory-contract-$$"
ABI_INCLUDE_DIR="$ROOT/crates/kirin_hypha_ffi/include"
# Keep native objects under the already-ignored Cargo target tree. Re-running this gate now
# recompiles only changed JUCE sources; CI workspaces are fresh, so release verification remains
# independent there. Set KIRIN_HYPHA_NATIVE_TEST_BUILD to isolate a diagnostic run if needed.
PRE_DISPLAY_BUILD="${KIRIN_HYPHA_NATIVE_TEST_BUILD:-${CARGO_TARGET_DIR:-$ROOT/target}/hypha-release-native-tests}"
cleanup() {
  if [[ "$PLAN" == true ]]; then return; fi
  cmake -E rm -f "$UI_CONTRACT_BIN"
  cmake -E rm -f "$OBSERVATORY_CONTRACT_BIN"
}
trap cleanup EXIT

run() {
  echo "==> $*"
  if [[ "$PLAN" == false ]]; then "$@"; fi
}

count_ignored() {
  local test_target="$1"
  cargo test -p kirin_hypha_ffi --test "$test_target" --locked --features native-test-support -- --ignored --list 2>/dev/null \
    | grep -c ': test' \
    || true
}

assert_ignored_count() {
  local test_target="$1"
  local expected="$2"
  local actual
  actual="$(count_ignored "$test_target")"
  if [[ "$actual" != "$expected" ]]; then
    echo "release gate inventory mismatch: $test_target ignored tests=$actual expected=$expected" >&2
    exit 1
  fi
}

phase_checks() {
# Shipping producer/consumer contract. This includes measurement, Record writer, generation,
# pairing, TRACE publication, and error-path integration tests without treating the retired
# nih-plug editors as the AU/VST3 release shell.
run bash scripts/test_lightweight_contract.sh
run node --test scripts/public_history.test.mjs
run node scripts/check_public_history.mjs --tip HEAD
run node --test scripts/check_stopped_rows_pending.test.mjs
run node scripts/check_stopped_rows_pending.mjs
run node --test scripts/check_aax_sdk_absence.test.mjs
run node scripts/check_aax_sdk_absence.mjs
run node --test scripts/ls_release/aax_distribution.test.mjs
run node --test scripts/ls_release/aax_submission_archive.test.mjs
run node --test scripts/ls_release/aax_notarization_flow.test.mjs
run node scripts/test_build_aax_universal.mjs
run node --test scripts/research/review/review.test.mjs
run node --test scripts/research/review/evaluate_review_answers.test.mjs
run node --test scripts/ls_release/release_metadata.test.mjs scripts/ls_release/windows_primary_metadata.test.mjs scripts/ls_release/pkg_payload_modes.test.mjs scripts/ls_release/pkg_app_helper.test.mjs
run node --test scripts/windows/windows_installer.test.mjs scripts/windows/unsigned_vst3_provenance.test.mjs scripts/windows/windows_vst3_bundle.test.mjs scripts/windows/windows_aax_bundle.test.mjs
run node --test scripts/windows/inno_signing.test.mjs
run node --test scripts/windows/installer_same_scope_recovery.test.mjs scripts/windows/installer_preserve_fresh_lifecycle.test.mjs
run node --test scripts/ls_release/pkg_recovery_scripts.test.mjs scripts/ls_release/pkg_distribution_checks.test.mjs scripts/device_round.test.mjs scripts/ci_job_inventory.test.mjs
run node --test scripts/windows/installer_aax_manifest_roles.test.mjs
# These are source/synthetic package checks, not installation or a release.
# Component analysis on macOS also proves the real tool path in a temp fixture.
run node --test scripts/ls_release/pkg_component_plist.test.mjs scripts/ls_release/pkg_forbidden_diagnostics.test.mjs
run node --test scripts/check_app_post_lifecycle.test.mjs
run node --test scripts/updates/update_manifest.test.mjs scripts/updates/update_key_binding.test.mjs scripts/updates/update_binary_slices.test.mjs scripts/updates/winhttp_transport.test.mjs scripts/updates/macos_transport.test.mjs scripts/check_hypha_update_ui.mjs scripts/check_hypha_update_isolation.mjs

# Pure C++ contract used by the common AU/VST3 editor. This deliberately runs before any JUCE
# bundle build and blocks mismatched dimensions, bounds, ABI contracts, fonts, colours, or shared
# UI constants while remaining independent of host/plugin-format wrappers.
run "${CXX:-c++}" -std=c++17 -Wall -Wextra -Wpedantic -Werror \
  -I "$ABI_INCLUDE_DIR" \
  juce_shell/tests/ui_contract_test.cpp -o "$UI_CONTRACT_BIN"
run "$UI_CONTRACT_BIN"

# New shell anatomy is independent of the legacy Meters layout. Pin all five PRE/POST sizes and
# the optional Guide context before either transport or JUCE rendering is connected to it.
run "${CXX:-c++}" -std=c++17 -Wall -Wextra -Wpedantic -Werror \
  juce_shell/tests/observatory_contract_test.cpp -o "$OBSERVATORY_CONTRACT_BIN"
run "$OBSERVATORY_CONTRACT_BIN"

# Release-owned Rust code must remain warning-free. Upstream vendor crates are outside this gate.
run cargo clippy -p kirin_measure -p kirin_hypha_ffi -p xtask --all-targets --locked -- -D warnings
run cargo clippy -p hypha_pre -p hypha_post -p hypha_gui --all-targets --locked -- -D warnings
}

phase_native1() { phase_native 1; }
phase_native2() { phase_native 2; }
phase_native3() { phase_native 3; }
phase_native4() { phase_native 4; }
phase_native() {
local shard="${1:-0}"
local shard_args=()
if [[ "$shard" != 0 ]]; then shard_args=(-I "$shard,,4"); fi
# The pinned JUCE submodule is intentionally pristine in a clean checkout. Both the runtime
# build below and xtask's wrapper parity checks consume the tracked build-time patch stack, so
# materialize that exact state here instead of relying on a developer's existing submodule tree.
run bash scripts/apply_juce_patches.sh

# Execute the file-backed PRE consumer and native UI contract in the same optimized configuration
# that ships. The UI contract includes hard paint-time ceilings, so a Debug build would measure
# assertion/instrumentation overhead instead of the production renderer and vary by runner class.
PRE_DISPLAY_CMAKE_ARGS=(
  -S juce_shell
  -B "$PRE_DISPLAY_BUILD"
  -DKIRIN_HYPHA_BUILD_PRE_DISPLAY_TESTS=ON
  -DKIRIN_HYPHA_BUILD_UI_RENDER_TESTS=ON
  -DKIRIN_HYPHA_BUILD_SURROUND_ADMISSION_TEST=ON
  -DKIRIN_HYPHA_BUILD_REFERENCE_AUDITION_TESTS=ON
  -DKIRIN_HYPHA_BUILD_UPDATE_TESTS=ON
  -DCMAKE_BUILD_TYPE=Release
  -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
)
if [[ "$(uname -s)" == "Darwin" ]]; then
  PRE_DISPLAY_CMAKE_ARGS+=("-DCMAKE_OSX_ARCHITECTURES=$(uname -m)")
  # Evidence for clock-proof loss on the ARM64 runner. Test executable only: shipping
  # processor flags, the 60-second deadline, PCM oracle and safety criteria stay unchanged.
  PRE_DISPLAY_CMAKE_ARGS+=("-DKIRIN_HYPHA_TIMING_PRODUCT_DIAGNOSTIC=ON")
fi
run cmake "${PRE_DISPLAY_CMAKE_ARGS[@]}"
JUCE_TEST_TARGETS=(
  KirinIsolatedAutoResultScope
  KirinIsolatedStoppedCadenceIdle
  KirinIsolatedMeasureFeedbackMode
  KirinIsolatedDeviceBufferOffer
  KirinIsolatedAutoResultHeading
  KirinIsolatedAutoEndReason
  KirinIsolatedWitnessDiagnosis
  KirinIsolatedStoppedPairThreads
  KirinIsolatedAutoCpuWindowCount
  KirinIsolatedAutoLoadWindow
  KirinIsolatedAppDisplayNameLine
  KirinIsolatedStoppedCallbackLifecycle
  KirinIsolatedPairedClockWorkerHandoff
  KirinIsolatedProductStoppedPilotNativePrereqV2
  KirinIsolatedProductStoppedPilotFencedReviewV2
  KirinIsolatedProductStoppedCadenceRegistryV2
  KirinIsolatedConfirmedDeviceBuffer
  KirinIsolatedProductMeasuredStoppedPlanV2
  KirinIsolatedProductMeasuredStoppedPairInputV2
  KirinIsolatedProductStoppedCadenceWireV2
  KirinIsolatedMeasuredStoppedCadenceProducerV2
  KirinIsolatedU07ReceiptCoverage
  KirinIsolatedStoppedVstNotice
  KirinIsolatedCurrentFormatNotice
  KirinIsolatedPostHelperQuiesceShutdown
  KirinIsolatedWinAppCaptureTerminal
  KirinIsolatedPostHelperIdleWait
  KirinIsolatedMeasureWindowsPath
  KirinIsolatedStoppedCallbackMatrix
  KirinIsolatedReaperRate
  KirinIsolatedVuDelay
  KirinIsolatedReaperStoppedTopology
  KirinIsolatedCubaseAdmissionStages
  KirinIsolatedAuditPhysicalPath
  KirinIsolatedVu49BoundWorkerProjection
  KirinIsolatedSavedDisconnectFlag
  KirinIsolatedProductStoppedPilotReceiveV2
  KirinIsolatedProductStoppedPilotAuthorizedHandoffV2
  KirinIsolatedHeldFormatTimerResources
  KirinIsolatedVuUnpositionedLocalCadence
  KirinIsolatedMacDiagnosticBufferCache
  KirinIsolatedTimePageState
  KirinIsolatedWindowsHostIdentityProbe
  KirinIsolatedPostAppCurrentLevelText
  KirinIsolatedBlindRevealedGainOrder
  KirinIsolatedStoppedTimeHistory
  KirinIsolatedMeasureStopReasonFeedback
  KirinIsolatedReaperDirectSend
  KirinIsolatedReaperSoleWayOut
  KirinIsolatedReaperStoppedHostAlias
  KirinIsolatedSonarDiagnosticLabel
  KirinIsolatedLiveCompareFreshPeak
  KirinIsolatedReferenceMatchBasis
  KirinIsolatedSpectrumProbeSupport
  KirinIsolatedPlaybackHostObservation
  KirinIsolatedTimeLatestRunFocus
  KirinIsolatedPlaybackIngressOwner
  KirinIsolatedVuFrameCadence
  KirinIsolatedMeasureCompactInventory
  KirinSurroundProductAdmissionContractTests
  KirinB17LiveDeltaRestartTests
  KirinInitialSourcePhaseWaitTests
  KirinBlindPreferenceTrialTests
  KirinReferenceMetricSeriesTests
  KirinReferenceMetricScanTests
  KirinReferenceMetricJobTests
  KirinReferenceMetricPageReaderTests
  KirinReferenceMetricSourceScanTests
  KirinMetricNeedleTests
  KirinMetricSharedZeroTests
  KirinReferenceMetricSetRuntimeTests
  KirinReferenceMetricSetSourceTests
  Kirin_easy_to_try_Tests
  Kirin_reaper_loop_entry_Tests
  Kirin_logic_cycle_entry_Tests
  Kirin_logic_cycle_replay_Tests
  Kirin_reaper_pdc_adapter_Tests
  Kirin_chain_trace_burst_Tests
  Kirin_reaper_clock_Tests
  Kirin_reaper_correspondence_Tests
  Kirin_reaper_fault_Tests
  KirinReaperListenProductTests
  KirinAppearanceContractTests
  KirinGuideFrequencyOverlayContractTests
  KirinRendererLeaseTests
  KirinFutureHostStatusTests
  KirinIntegratedHostStatusTests
  KirinAuTransportResetTests
  KirinPreContentTimingTests
  KirinPostContentTimingTests
  KirinContentTimingProductTests
  KirinUpdate_manifest_Tests
  KirinUpdate_store_Tests
  KirinUpdate_checker_Tests
  KirinHostIdentityTests
  KirinPreDisplayRuntimeTests
  KirinCaptureWorkAttachmentTests
  KirinUiRenderContractTests
  KirinAppCompareFactsTests
  KirinAppCompareWireTests
  hypha_app_compare_mac_packet_contract
  KirinAppCompareReceiverTests
  KirinAppHelperCaptureQueueTests
  KirinWinAppPacketContinuityTests
  KirinAppSourceReplacementTests
  KirinAppCompareSmallPacketsTests
  KirinAppCompareRefOutputTests
  KirinPostAppRateConverterTests
  KirinAppCompareSyntheticTests
  KirinAppCompareMeasurementTests
  KirinVuNeedleMotionTests
  KirinMeasureSurfaceContractTests
  KirinMeasureFileWorkerContractTests
  KirinMeasureRecoveryWorkerContractTests
  KirinSnapshotAbiContractTests
  KirinWatchTransientViewTests
  KirinAttackUiContractTests
  KirinReferenceAuditionRuntimeTests
  KirinPairPreviewLifetimeTests
  KirinReferenceContentCorrelationTests
  KirinOutputOwnershipTests
  KirinReferenceAudioPagesTests
  KirinReferenceAudioStreamingTests
  KirinLocalBlindCaptureTests
  KirinLocalBlindTrialTests
  KirinLocalBlindHostContextTests
  KirinLocalBlindPreparationTests
  KirinLocalBlindCaptureServiceTests
  KirinLocalBlindCapturePairComparisonTests
  KirinLocalBlindPdcValidationDelayTests
  KirinLocalBlindProductTests
  KirinEditorSurfaceProductTests
  KirinLayoutSliceCoverage
  KirinShortcutPRETests
  KirinShortcutPOSTTests
  KirinReferenceAuditionComponentTests
  KirinHyphaReferencePreviewRenderer
  KirinLiveCompareCorrespondenceTests
  KirinChainTraceTests
  KirinLiveCompareTimingTests
  KirinLiveTimingProductTests
  KirinLiveCompareLoopTests
  KirinLiveCompareLoopFeasibilityTests
  KirinLiveCompare_reentry_Tests
  KirinLiveCompare_gain_snapshot_Tests
  Kirin_live_blind_session_Tests
  Kirin_live_compare_completion_Tests
  Kirin_live_compare_authority_Tests
  KirinLiveBlindProductTests
  KirinLiveRecoveryProductTests
  KirinLiveChainTimingProductTests
  KirinLiveReentryProductTests
  KirinLiveCompareLifecycleTests
  KirinLivePublicationPRETests
  KirinLivePublicationPOSTTests
  KirinStoragePathsTests KirinAtomicFileTests
  KirinReferenceLowerAProductTests
  KirinReferenceListenProductTests
  KirinLiveCompareSessionTests
  KirinLiveCompareMatchTests
  KirinLiveComparePinProductTests
  KirinLiveCompareOffsetProductTests
  KirinLiveCompareAaxGroupProductTests
  KirinAudioUnitAnalysisClockTests
  KirinReaperAnalysisClockTests
  KirinHostContentClockPolicyTests
  KirinAutomaticPairProductTests
  KirinAutomaticPairContentionTests
  KirinAutomaticPairGuardTests
  KirinAutomaticPairOrderTests
  KirinListenTextLayoutTests
  KirinReaperW5LinearProductTests
  KirinContentAnalysisClockTests
  KirinContentAnalysisProductTests
  KirinProductWallClockTests
  KirinShippingWallClockTests
  KirinProcessorWallClockTests
  KirinAnalysisProductWaitTests
  KirinAnalysisProductTimingTests
  KirinAaxAnalysisClockTests
  KirinAaxAnalysisProductTests
)
JUCE_TEST_REGEX='^(kirin_measure_surface_contract|kirin_measure_file_worker_contract|kirin_measure_recovery_worker_contract|kirin_measure_recovery_worker_independence|kirin_measure_current_terrain_hint|kirin_auto_readonly_delta_chart|kirin_auto_readonly_top_five|kirin_app_compare_facts|kirin_app_compare_ref_output|kirin_app_compare_ref_processor|kirin_app_compare_ref_no_control_locks|kirin_app_compare_ref_small_packets|kirin_app_compare_ref_return_interleave|kirin_post_app_rate_converter|hypha_app_compare_mac_packet_contract|hypha_app_compare_mac_process_identity|kirin_app_compare_match_1|kirin_app_compare_match_2|kirin_app_compare_match_3|kirin_app_compare_match_4|kirin_app_compare_match_5|kirin_app_compare_match_6|kirin_app_compare_latency_1|kirin_app_compare_latency_2|kirin_app_compare_latency_3|kirin_app_compare_latency_4|kirin_app_compare_latency_5|kirin_app_compare_latency_6|kirin_app_compare_latency_7|kirin_app_compare_latency_8|kirin_shortcut_pre_actions|kirin_shortcut_post_actions|kirin_shortcut_windows_space_model|kirin_watch_transient_view|kirin_watch_transient_editor|kirin_aax_stereo_alignment_restart_product|kirin_aax_stereo_alignment_publication_product|kirin_aax_stereo_alignment_recovery_product|kirin_aax_stereo_alignment_blind_bypass_product|kirin_aax_stereo_alignment_blind_clock_credit_product|kirin_aax_stereo_alignment_blind_answerability_1_product|kirin_aax_stereo_alignment_blind_answerability_2_product|kirin_aax_stereo_alignment_blind_answerability_3_product|kirin_aax_stereo_alignment_blind_answerability_4_product|kirin_aax_stereo_alignment_blind_answerability_5_product|kirin_aax_stereo_alignment_blind_fallback_product|kirin_aax_stereo_alignment_blind_repeat_product|kirin_aax_stereo_alignment_chain_product|kirin_aax_stereo_alignment_outboard_product|kirin_aax_mono_alignment_restart_product|kirin_aax_mono_alignment_publication_product|kirin_aax_mono_alignment_recovery_product|kirin_aax_mono_alignment_blind_bypass_product|kirin_aax_mono_alignment_blind_clock_credit_product|kirin_aax_mono_alignment_blind_fallback_product|kirin_aax_mono_alignment_blind_repeat_product|kirin_aax_stereo_alignment_blind_public_receipt_product|kirin_aax_mono_alignment_blind_public_receipt_product|kirin_aax_mono_alignment_chain_product|kirin_aax_mono_alignment_outboard_product|kirin_automatic_pair_product|kirin_automatic_pair_contention|kirin_automatic_pair_multiple|kirin_automatic_pair_manual|kirin_automatic_pair_manual_retry|kirin_automatic_pair_badge_expired|kirin_automatic_pair_badge_refresh|kirin_automatic_pair_badge_focus|kirin_automatic_pair_disconnect|kirin_automatic_pair_restore|kirin_automatic_pair_owned|kirin_automatic_pair_playing|kirin_automatic_pair_listen|kirin_automatic_pair_blind|kirin_automatic_pair_record|kirin_automatic_pair_stale|kirin_automatic_pair_late|kirin_automatic_pair_menu_disconnect|kirin_automatic_pair_order_visible|kirin_automatic_pair_order_hidden|kirin_metric_try_read_format_lock|kirin_headless_watch_context_restore|kirin_restore_without_host_dirty|kirin_freq_project_state|kirin_freq_mono_transition|kirin_native_path_budget_setup|kirin_native_path_budget_cleanup|kirin_atomic_file|kirin_atomic_file_boundaries|kirin_native_path_budget_contract|kirin_product_wall_clock|kirin_shipping_wall_clock|kirin_processor_wall_clock|kirin_double_precision|kirin_double_precision_listen|kirin_reaper_loop_entry|kirin_reaper_wrap|kirin_logic_cycle_entry|kirin_logic_cycle_replay|kirin_reaper_pdc_adapter|kirin_chain_trace_burst|kirin_reaper_clock|kirin_reaper_correspondence|kirin_reaper_fault|kirin_reaper_listen_mono_product|kirin_reaper_listen_stereo_product|kirin_product_entry_contract|kirin_ui_typography_contract|kirin_appearance_contract|kirin_guide_frequency_overlay_contract|kirin_renderer_lease|kirin_future_host_status|kirin_integrated_host_status|kirin_shell_repair_ui|kirin_reference_source_repairs|kirin_reference_whole_song_library|kirin_reference_pending_fixture_probe|kirin_reference_version_reattach_intent|kirin_reference_source_ctime|kirin_reference_source_observed_swap|kirin_reference_source_mtime|kirin_reference_source_page_race|kirin_reference_source_render_race|kirin_reference_source_reader_swap|kirin_reference_source_pending|kirin_reference_source_hash_race|kirin_reference_source_contents|kirin_reference_source_replacement|kirin_reference_source_authority|kirin_reference_event_repairs|kirin_reference_page_switch|kirin_reference_page_first|kirin_reference_page_seek_publication|kirin_reference_page_range|kirin_reference_page_wait|kirin_editor_shell_repair|kirin_live_compare_memory|kirin_live_close_fade|kirin_au_reset_transport|kirin_pre_content_timing|kirin_pre_watch_link_baseline|kirin_pre_watch_link_ranges|kirin_pre_watch_link_visibility|kirin_pre_watch_link_fresh_off|kirin_post_content_timing|kirin_content_timing_product|kirin_listen_text_layout|kirin_listen_text_layout_return_tail|kirin_listen_text_layout_footer|kirin_listen_text_layout_blind_ui|kirin_listen_text_layout_blind_image|kirin_listen_text_layout_footer_restore|kirin_listen_text_layout_blind_trial_0|kirin_listen_text_layout_blind_trial_1|kirin_listen_text_layout_blind_trial_2|kirin_listen_text_layout_blind_trial_3|kirin_listen_text_layout_blind_trial_4|kirin_listen_text_layout_blind_trial_5|kirin_listen_text_layout_blind_trial_6|kirin_listen_text_layout_blind_trial_7|kirin_listen_text_layout_blind_trial_8|kirin_listen_text_layout_blind_trial_9|kirin_listen_text_layout_blind_trial_10|kirin_listen_text_layout_blind_trial_11|kirin_listen_text_layout_blind_trial_12|kirin_listen_text_layout_blind_trial_13|kirin_listen_text_layout_blind_trial_14|kirin_listen_text_layout_blind_trial_15|kirin_listen_text_layout_blind_trial_16|kirin_listen_text_layout_paint_0|kirin_listen_text_layout_paint_1|kirin_listen_text_layout_paint_2|kirin_listen_text_layout_paint_3|kirin_listen_text_layout_paint_4|kirin_listen_text_layout_paint_5|kirin_listen_text_layout_paint_6|kirin_listen_text_layout_paint_7|kirin_listen_text_layout_paint_8|kirin_listen_text_layout_paint_9|kirin_listen_text_layout_paint_10|kirin_listen_text_layout_paint_11|kirin_chain_trace|kirin_storage_paths_environment|kirin_storage_paths_sandbox|kirin_storage_paths_defaults|kirin_storage_paths_relative|kirin_storage_paths_unwritable|kirin_reaper_analysis_clock|kirin_host_content_clock_policy|kirin_content_analysis_stereo_missing_linear_product|kirin_content_analysis_stereo_missing_loop_product|kirin_content_analysis_stereo_missing_recovery_product|kirin_content_analysis_stereo_omitted_linear_product|kirin_content_analysis_stereo_omitted_loop_product|kirin_content_analysis_stereo_omitted_recovery_product|kirin_content_analysis_stereo_included_linear_product|kirin_content_analysis_stereo_included_loop_product|kirin_content_analysis_stereo_included_recovery_product|kirin_content_analysis_stereo_zero_linear_product|kirin_content_analysis_stereo_zero_loop_product|kirin_content_analysis_stereo_zero_recovery_product|kirin_au_analysis_stereo_missing_linear_product|kirin_au_analysis_stereo_missing_loop_product|kirin_au_analysis_stereo_missing_recovery_product|kirin_au_analysis_stereo_missing_cycle_listen_product|kirin_au_analysis_stereo_missing_cycle_blind_product|kirin_au_analysis_stereo_omitted_linear_product|kirin_au_analysis_stereo_omitted_loop_product|kirin_au_analysis_stereo_omitted_recovery_product|kirin_au_analysis_stereo_omitted_cycle_listen_product|kirin_au_analysis_stereo_omitted_cycle_blind_product|kirin_au_analysis_stereo_included_linear_product|kirin_au_analysis_stereo_included_loop_product|kirin_au_analysis_stereo_included_recovery_product|kirin_au_analysis_stereo_zero_linear_product|kirin_au_analysis_stereo_zero_loop_product|kirin_au_analysis_stereo_zero_recovery_product|kirin_au_analysis_stereo_zero_cycle_listen_product|kirin_au_analysis_stereo_zero_cycle_blind_product|kirin_reaper_analysis_stereo_missing_linear_product|kirin_reaper_analysis_stereo_missing_linear_jitter_product|kirin_reaper_analysis_stereo_missing_loop_product|kirin_reaper_analysis_stereo_missing_loop_jitter_product|kirin_reaper_analysis_stereo_missing_recovery_product|kirin_reaper_analysis_stereo_missing_recovery_jitter_product|kirin_content_analysis_mono_missing_linear_product|kirin_content_analysis_mono_missing_loop_product|kirin_content_analysis_mono_missing_recovery_product|kirin_content_analysis_mono_omitted_linear_product|kirin_content_analysis_mono_omitted_loop_product|kirin_content_analysis_mono_omitted_recovery_product|kirin_content_analysis_mono_included_linear_product|kirin_content_analysis_mono_included_loop_product|kirin_content_analysis_mono_included_recovery_product|kirin_content_analysis_mono_zero_linear_product|kirin_content_analysis_mono_zero_loop_product|kirin_content_analysis_mono_zero_recovery_product|kirin_au_analysis_mono_missing_linear_product|kirin_au_analysis_mono_missing_loop_product|kirin_au_analysis_mono_missing_recovery_product|kirin_au_analysis_mono_missing_cycle_listen_product|kirin_au_analysis_mono_missing_cycle_blind_product|kirin_au_analysis_mono_omitted_linear_product|kirin_au_analysis_mono_omitted_loop_product|kirin_au_analysis_mono_omitted_recovery_product|kirin_au_analysis_mono_omitted_cycle_listen_product|kirin_au_analysis_mono_omitted_cycle_blind_product|kirin_au_analysis_mono_included_linear_product|kirin_au_analysis_mono_included_loop_product|kirin_au_analysis_mono_included_recovery_product|kirin_au_analysis_mono_zero_linear_product|kirin_au_analysis_mono_zero_loop_product|kirin_au_analysis_mono_zero_recovery_product|kirin_au_analysis_mono_zero_cycle_listen_product|kirin_au_analysis_mono_zero_cycle_blind_product|kirin_reaper_analysis_mono_missing_linear_product|kirin_reaper_analysis_mono_missing_linear_jitter_product|kirin_reaper_analysis_mono_missing_loop_product|kirin_reaper_analysis_mono_missing_loop_jitter_product|kirin_reaper_analysis_mono_missing_recovery_product|kirin_reaper_analysis_mono_missing_recovery_jitter_product|kirin_analysis_product_wait|kirin_analysis_product_timing|kirin_au_analysis_clock|kirin_content_analysis_clock|kirin_aax_analysis_clock|kirin_aax_analysis_stereo_certified_product|kirin_aax_analysis_stereo_uncertified_product|kirin_aax_analysis_stereo_loop_product|kirin_aax_analysis_stereo_short_loops_product|kirin_aax_analysis_stereo_per_insert_product|kirin_aax_analysis_stereo_measured_loop_product|kirin_aax_analysis_mono_certified_product|kirin_aax_analysis_mono_uncertified_product|kirin_aax_analysis_mono_loop_product|kirin_aax_analysis_mono_short_loops_product|kirin_aax_analysis_mono_per_insert_product|kirin_aax_analysis_mono_measured_loop_product|kirin_snapshot_abi_contract|kirin_update_manifest|kirin_update_store|kirin_update_checker|kirin_host_identity|kirin_pre_display_runtime|kirin_capture_work_attachment|kirin_ui_render_contract|kirin_spectrum_path_reuse|kirin_vu_needle_motion|kirin_hybrid_vu_contract|kirin_lu_needle_contract|kirin_vu_animator_lifecycle|kirin_vu_frame_performance|kirin_vu_layer_parity|kirin_vu_frame_trace|kirin_time_history_contract|kirin_analysis_demand_contract|kirin_attack_ui_contract|kirin_reference_b_switch|kirin_reference_abcv_roles|kirin_reference_audition_runtime|kirin_reference_audition_component|kirin_reference_version_outside_wait_ui|kirin_reference_b_publication_readout|kirin_hypha_reference_preview_renderer|kirin_reference_audio_pages|kirin_reference_audio_streaming|kirin_reference_content_correlation|kirin_output_ownership|kirin_local_blind_capture|kirin_local_blind_trial|kirin_local_blind_host_context|kirin_local_blind_preparation|kirin_local_blind_capture_service|kirin_local_blind_capture_pair_comparison|kirin_local_blind_pdc_validation_delay|kirin_local_blind_product|kirin_local_blind_product_track|kirin_local_blind_product_aax|kirin_local_blind_product_aax_track|kirin_editor_queued_start_restore_product|kirin_editor_surface_product|kirin_pair_preview_lifetime|kirin_live_compare_correspondence|kirin_live_compare_timing|kirin_live_timing_product|kirin_live_chain_timing_product|kirin_live_initial_loop_product|kirin_live_compare_session|kirin_live_compare_match|kirin_live_compare_pin_product|kirin_live_compare_offset_product|kirin_live_compare_aax_group_product|kirin_live_compare_loop|kirin_live_compare_loop_feasibility|kirin_live_blind_session|kirin_live_compare_completion|kirin_live_compare_authority|kirin_live_recovery_presentation_product|kirin_live_recovery_notices_product|kirin_live_recovery_host_product|kirin_maximum_peak_resume_product|kirin_candidate_post_prepare_start_product|kirin_candidate_tail_loop_product|kirin_candidate_tail_pair_product|kirin_candidate_tail_all_product|kirin_live_blind_product|kirin_live_blind_reuse_product|kirin_live_blind_loop_product|kirin_live_blind_loop_stall_product|kirin_live_blind_fault_product|kirin_live_blind_fault_gap_product|kirin_live_blind_fault_content_product|kirin_live_blind_fault_stop_product|kirin_live_blind_approval_product|kirin_live_lifecycle_restore-active|kirin_live_lifecycle_restore-invalid|kirin_live_lifecycle_restore-preparing|kirin_live_lifecycle_restore-approval|kirin_live_lifecycle_held|kirin_live_lifecycle_finishing|kirin_live_lifecycle_out-of-range|kirin_live_lifecycle_reuse-held|kirin_live_lifecycle_restore-matched-listen|kirin_reference_lower_a_product|kirin_reference_lower_a_double_product|kirin_reference_listen_product|kirin_reference_initial_source_product|kirin_reference_initial_source_phase_wait|kirin_easy_to_try|kirin_live_compare_reentry|kirin_live_compare_gain_snapshot|kirin_live_reentry_stop_product|kirin_live_reentry_seek_product|kirin_live_reentry_clock_product|kirin_live_reentry_restore_product|kirin_live_reentry_end_product|kirin_live_reentry_blind-stop_product|kirin_live_reentry_compensation_product|kirin_live_reentry_seek-odd_product|kirin_live_reentry_pending-odd_product|kirin_live_reentry_proof-odd_product|kirin_live_reentry_pair-clear_product|kirin_live_reentry_pair-set_product|kirin_live_reentry_clock-blind_product|kirin_live_reentry_preparing-clock_product|kirin_live_reentry_preparing-stop_product|kirin_live_reentry_reuse_product|kirin_live_reentry_pending-end_product|kirin_live_reentry_restore-blind_product|kirin_live_reentry_failure-named_product|kirin_live_reentry_preparing-dc_product|kirin_live_reentry_preparing-content_product|kirin_live_reentry_preparing-seek_product|kirin_live_reentry_match-span-restart_product|kirin_live_reentry_match-span-compensation_product|kirin_live_publication_PRE_state-only|kirin_live_publication_PRE_shared-ring|kirin_live_publication_POST_state-only|kirin_live_publication_POST_shared-ring|kirin_live_publication_PRE_storage-only|kirin_live_publication_POST_storage-only|kirin_live_publication_PRE_duplicate|kirin_live_publication_POST_duplicate|kirin_native_storage_guard_setup|kirin_native_storage_guard_cleanup|kirin_native_storage_guard_contract|kirin_logic_analysis_mono_included_cycle_freq_listen_product|kirin_logic_analysis_mono_included_cycle_sharp_listen_product|kirin_logic_analysis_mono_included_cycle_blind_product|kirin_logic_analysis_mono_zero_cycle_freq_listen_product|kirin_logic_analysis_mono_zero_cycle_sharp_listen_product|kirin_logic_analysis_mono_zero_cycle_blind_product|kirin_logic_analysis_stereo_included_cycle_freq_listen_product|kirin_logic_analysis_stereo_included_cycle_sharp_listen_product|kirin_logic_analysis_stereo_included_cycle_blind_product|kirin_logic_analysis_stereo_zero_cycle_freq_listen_product|kirin_logic_analysis_stereo_zero_cycle_sharp_listen_product|kirin_logic_analysis_stereo_zero_cycle_blind_product|kirin_live_recovery_choice_product|kirin_live_recovery_trace_product|kirin_blind_preference_trial|kirin_reference_balance_alignment|kirin_reference_balance_overlay|kirin_reference_balance_approval|kirin_reference_balance_target_sizes|kirin_reference_balance_compact_fit|kirin_reference_balance_follow|kirin_reference_balance_range_label|kirin_reference_change_notes_ui|kirin_reference_metric_series|kirin_reference_metric_scan|kirin_reference_metric_job|kirin_reference_metric_page_reader|kirin_reference_metric_source_scan|kirin_metric_needle|kirin_metric_shared_zero|kirin_reference_metric_set_runtime|kirin_metric_face_contract|kirin_reference_metric_set_source|kirin_reference_change_notes|kirin_readability_fixes_visual|kirin_session_coverage_diagnostic|kirin_storage_write_guard_startup|kirin_pre_display_write_guard_startup|kirin_w5_reaper_linear_480_gain_delta|kirin_w5_reaper_linear_seek_drops_window|kirin_w5_reaper_linear_pdc_change_drops_window|kirin_surround_product_admission_contract|kirin_b17_live_delta_restart|kirin_p07_notice_language_contract|kirin_p07_notice_footer_contract|kirin_ui_feedback_link_contract|kirin_spectrum_aperture_row|kirin_reference_preparation_status|kirin_app_compare_wire_version_boundary|kirin_app_compare_wire_length_boundary|kirin_app_compare_wire_features_boundary|kirin_app_compare_wire_session_boundary|kirin_app_compare_wire_generation_boundary|kirin_app_compare_wire_format_generation_boundary|kirin_app_compare_wire_sequence_boundary|kirin_app_compare_wire_first_frame_boundary|kirin_app_compare_wire_frame_count_boundary|kirin_app_compare_wire_capture_time_boundary|kirin_app_compare_wire_rate_boundary|kirin_app_compare_wire_layout_boundary|kirin_app_compare_wire_pcm_length_boundary|kirin_app_compare_wire_gap_boundary|kirin_app_compare_wire_reject_version|kirin_app_compare_wire_reject_features|kirin_app_compare_wire_reject_length|kirin_app_compare_wire_reject_required|kirin_app_compare_receiver_fail_full|kirin_app_compare_receiver_fail_sequence|kirin_app_compare_receiver_fail_stale|kirin_app_compare_receiver_fail_gap|kirin_app_compare_receiver_fail_deadline|kirin_app_compare_receiver_fail_disconnected|kirin_app_compare_receiver_fail_protected|kirin_app_compare_receiver_format_441_mono|kirin_app_compare_receiver_format_441_stereo|kirin_app_compare_receiver_format_480_mono|kirin_app_compare_receiver_format_480_stereo|kirin_app_compare_receiver_format_960_mono|kirin_app_compare_receiver_format_960_stereo|kirin_app_compare_receiver_generation_before_read|kirin_app_compare_receiver_generation_after_read|kirin_app_compare_receiver_generation_before_output|kirin_app_compare_synthetic_idle|kirin_app_compare_synthetic_permission|kirin_app_compare_synthetic_denied|kirin_app_compare_synthetic_no_playback|kirin_app_compare_synthetic_valid|kirin_app_compare_synthetic_protected|kirin_app_compare_synthetic_interrupted|kirin_app_compare_synthetic_stopped|kirin_app_compare_synthetic_unsupported|kirin_app_compare_synthetic_unknown_route|kirin_app_compare_synthetic_exclude_a_only|kirin_app_compare_synthetic_exclude_after_stop|kirin_app_compare_synthetic_exclude_record|kirin_app_compare_synthetic_exclude_realtime|kirin_app_compare_synthetic_exclude_offline|kirin_app_compare_synthetic_exclude_unknown_destination|kirin_app_compare_synthetic_exclude_diagnostic)$'
# Check all live comparison cases, including LOOP and recovery, plus both stopped-result cases.
JUCE_TEST_REGEX="${JUCE_TEST_REGEX:0:${#JUCE_TEST_REGEX}-2}|kirin_path2_(full|quick)_post_stopped_ui)$"
JUCE_TEST_REGEX="${JUCE_TEST_REGEX:0:${#JUCE_TEST_REGEX}-2}|kirin_app_compare_receiver_soak_virtual_hour_reuse|kirin_app_helper_capture_queue|kirin_win_app_packet_continuity|kirin_app_source_replacement|kirin_app_native_rate_buffer_matrix|kirin_all_surface_text_v3|kirin_measure_app_text_matrix|kirin_stopped_format_transition)$"
# Standard C++ contracts use the same release inventory, with assertions still enabled.
JUCE_TEST_REGEX="${JUCE_TEST_REGEX:0:${#JUCE_TEST_REGEX}-2}|kirin_isolated_(vu49_projection|saved_disconnect_flag|stopped_pilot_receive_v2|measured_stopped_plan_v2|measured_stopped_cadence_v2|stopped_pilot_native_prereq_v2|measured_stopped_pair_input_v2|stopped_pilot_fenced_v2|stopped_cadence_wire_v2|stopped_pilot_handoff_v2|held_format_timer|vu_unpositioned_local|mac_diagnostic_buffer_cache|time_page_state|windows_host_identity_probe|post_app_current_level_text|blind_revealed_gain_order|stopped_time_history|measure_stop_reason_feedback|reaper_direct_send|reaper_sole_way_out|reaper_stopped_host_alias|sonar_diagnostic_label|live_compare_fresh_peak|reference_match_basis|spectrum_probe_support|playback_host_observation|time_latest_run_focus|playback_ingress_owner|vu_frame_cadence|measure_compact_inventory|stopped_cadence_registry_v2|confirmed_device_buffer|u07_receipt_coverage|stopped_vst_notice|current_format_notice|post_helper_quiesce_shutdown|win_app_capture_terminal|post_helper_idle_wait|measure_windows_path|stopped_callback_matrix|reaper_rate|vu_delay|reaper_stopped_topology|cubase_admission_stages|audit_physical_path|auto_result_scope|auto_end_reason|witness_diagnosis|stopped_pair_threads|auto_cpu_window_count|auto_load_window|stopped_cadence_idle|measure_feedback_mode|device_buffer_offer|auto_result_heading|app_display_name_line|stopped_callback_lifecycle|paired_clock_worker_handoff))$"
# The surface test's language and size checks run as their own tests, with a cell-coverage contract.
JUCE_TEST_REGEX="${JUCE_TEST_REGEX:0:${#JUCE_TEST_REGEX}-2}|kirin_editor_ordinary_(language-small|language-middle|language-large-meters|language-large-analysis|resize)|kirin_editor_layout_slice_coverage)$"
JUCE_TEST_COUNT=580
# The cancellable Reference device reader and these direct-reader cases are Apple-only.
if [[ "$(uname -s)" == "Darwin" ]]; then
  JUCE_TEST_REGEX="${JUCE_TEST_REGEX:0:${#JUCE_TEST_REGEX}-2}|kirin_reference_v_direct_(claims|seek|choice|late|retire|expiry|pcm|press|shutdown|resume|path-callback|old-shutdown|blind-past-end|blind-callback-gap-past-end|blind-manifest-omission|blind-reattach-same|blind-reattach-other|blind-reattach-expired|blind-reattach-retained|blind-reattach-closed|blind-reattach-read-retry|reattach-normal-resume|reattach-normal-late|reattach-normal-repeat|reattach-normal-retained|reattach-first-expired|reattach-first-closed|reattach-next-publication|reattach-new-path|reattach-copy-blocked|reattach-failure-lifetime|reattach-stale-proof|reattach-reuse-copy|blind-reattach-end|reattach-copy-required|reattach-blocked-reader|blind-expiry-race|slow-normal-read|retired-refill|blind-publication|resume-past-end|resume-expiry-outside|resume-worker-unavailable|resume-realign-later-copy)|hypha_app_helper_synthetic_smoke)\$"
  JUCE_TEST_REGEX="${JUCE_TEST_REGEX:0:${#JUCE_TEST_REGEX}-2}|kirin_mac_app_picker_accessibility)$"
  JUCE_TEST_TARGETS+=(hypha_app_helper KirinMacAppPickerAccessibilityTests)
  JUCE_TEST_COUNT=626
fi

# Actual receiver/license/paired Record run while the update worker is held. These
# are not sentinel files and must be present in every supported native test build.
UPDATE_INTEGRATION_TARGETS=(KirinUpdateRuntimeIntegrationTests KirinUpdate_http_response_Tests)
UPDATE_INTEGRATION_REGEX='^(kirin_update_runtime_(off|success|failure|cancel|lifetime)|kirin_update_http_response)$'
# CTest also selects real-storage and path-budget setup/cleanup for every native test;
# the inventory counts all four fixture tests with the selected native bodies.
UPDATE_INTEGRATION_COUNT=10
if [[ "$(uname -s)" == "Darwin" ]]; then
  UPDATE_INTEGRATION_TARGETS+=(KirinUpdate_transport_mac_Tests)
  UPDATE_INTEGRATION_REGEX='^(kirin_update_runtime_(off|success|failure|cancel|lifetime)|kirin_update_http_response|kirin_update_transport_mac)$'
  UPDATE_INTEGRATION_COUNT=11
fi
# Compare the entire configured CTest registry before building or running any selected test.
# Exclusions are exact names with reasons, never a broad regex that could hide new tests.
run node scripts/check_native_test_inventory.mjs --build-dir "$PRE_DISPLAY_BUILD" --config Release \
  --exclusions scripts/release_native_test_exclusions.json \
  --group "$JUCE_TEST_COUNT" "$JUCE_TEST_REGEX" \
  --group "$UPDATE_INTEGRATION_COUNT" "$UPDATE_INTEGRATION_REGEX"
run node scripts/check_native_build_targets.mjs --build-dir "$PRE_DISPLAY_BUILD" --config Release \
  --targets "${JUCE_TEST_TARGETS[@]}" "${UPDATE_INTEGRATION_TARGETS[@]}"
run node scripts/check_native_compile_sharing.mjs "$PRE_DISPLAY_BUILD/compile_commands.json"

# The aggregate owns every configured native target (also compile-only contracts).
# Keep the selected target list above as the explicit release inventory.
run cmake --build "$PRE_DISPLAY_BUILD" --target KirinNativeTests --config Release \
  --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-2}"
# Keep the existing one-retry policy for real GUI/IPC deadlines. Callback continuity now uses
# the fixture clock; deliberate host gaps remain explicit clock advances and must still pass
# kirin_live_blind_loop_stall_product. Two failures still fail the gate.
if [[ "$PLAN" == true ]]; then
  LIVE_RETRY_REGEX='live-product-tests-from-ctest-inventory'
else
LIVE_RETRY_REGEX="^($(ctest --test-dir "$PRE_DISPLAY_BUILD" --build-config Release -N -R "$JUCE_TEST_REGEX" \
  | sed -n 's/^ *Test *#[0-9]*: \(kirin_live_[^ ]*_product\)$/\1/p' | paste -sd '|' -))\$"
fi
run node scripts/check_native_shards.mjs --build-dir "$PRE_DISPLAY_BUILD" --config Release --shards 4 \
  --group "$JUCE_TEST_REGEX" "$LIVE_RETRY_REGEX" \
  --group "$LIVE_RETRY_REGEX" '' --group "$UPDATE_INTEGRATION_REGEX" ''
# A failed selection must not hide failures in later groups. Preserve each CTest exit status
# in the final phase result; cancellation/build/inventory failures still stop before tests.
local failed=0
run ctest --test-dir "$PRE_DISPLAY_BUILD" --build-config Release \
  --output-on-failure --no-tests=error ${shard_args[@]+"${shard_args[@]}"} -R "$JUCE_TEST_REGEX" -E "$LIVE_RETRY_REGEX" || failed=1
run ctest --test-dir "$PRE_DISPLAY_BUILD" --build-config Release \
  --output-on-failure --no-tests=error ${shard_args[@]+"${shard_args[@]}"} --repeat until-pass:2 -R "$LIVE_RETRY_REGEX" || failed=1
run ctest --test-dir "$PRE_DISPLAY_BUILD" --build-config Release \
  --output-on-failure --no-tests=error ${shard_args[@]+"${shard_args[@]}"} -R "$UPDATE_INTEGRATION_REGEX" || failed=1
return "$failed"

}

phase_rust() {
# The measurement oracles run one by one; unoptimised they alone exceed the CI budget. Optimise, and
# keep every debug assertion and overflow check of the dev profile.
local -x CARGO_PROFILE_DEV_OPT_LEVEL=2
# xtask checks the patched wrapper source even when this phase runs on its own runner.
run bash scripts/apply_juce_patches.sh
run cargo test -p kirin_measure --locked
run cargo test -p kirin_hypha_ffi --locked
run cargo test -p kirin_hypha_ffi --locked --features native-test-support
# Keep legacy VST3 identity and Record styling covered without using these editors as shipping
# AU/VST3 bundles. Their compatibility modules remain separate from the JUCE product surface.
run cargo test -p hypha_pre -p hypha_post -p hypha_gui --locked
run cargo test -p vst3-com --locked --test vtable_expression
# Each paired SHARP view runs one exact PRE/POST pair. The local LIVE view runs one POST analyzer;
# quantify both allowed LIVE slots in the same optimized configuration that ships.
# CI judges calibrated ratios; local release probes judge absolute CPU <18%, with ratios diagnostic only.
local perf_absolute=0
if [[ -z "${GITHUB_ACTIONS:-}" ]]; then perf_absolute=1; fi
run env KIRIN_HYPHA_PERF_ABSOLUTE="$perf_absolute" cargo test -p kirin_measure --release --locked \
  one_visible_pair_continuous_sharpness_worker_budget_is_quantified \
  --lib -- --ignored --nocapture
run env KIRIN_HYPHA_PERF_ABSOLUTE="$perf_absolute" cargo test -p kirin_measure --release --locked \
  two_post_absolute_workers_fit_the_optional_analysis_budget \
  --lib -- --ignored --nocapture

# The C++ shell consumes the static C ABI, not Rust's rlib symbols. Build that exact archive and
# require the restart locator entry points to be exported definitions before any plugin bundle.
run cargo build -p kirin_hypha_ffi --locked
run check_ffi_symbols

# Static contracts for the common JUCE AU/VST3 shell, audio-thread safety, packaging, and CI.
# xtask reads the whole locked graph offline (every target); a CI cache keeps only the crates it built.
run cargo fetch --locked
run cargo test -p xtask --locked
}

check_ffi_symbols() {
FFI_ARCHIVE="${CARGO_TARGET_DIR:-target}/debug/libkirin_hypha_ffi.a"
# Apple nm from the installed Xcode can be older than rustc's LLVM and report unsupported debug
# attributes for unrelated dependency objects. It still emits the public symbol table for this
# crate; discard those diagnostic-only failures and require our entries to be defined (`T`).
FFI_SYMBOLS="$(nm -g "$FFI_ARCHIVE" 2>/dev/null || true)"
for symbol in kirin_hypha_poll_attack_navigation_v2 kirin_hypha_poll_meter_session_v2 \
              kirin_hypha_poll_time_snapshot_v2 kirin_hypha_poll_attack_band_summary_v2 \
              kirin_hypha_request_attack_single_v2 kirin_hypha_poll_attack_single_v2 \
              kirin_hypha_cancel_attack_single_v2 kirin_hypha_snapshot_abi_contract kirin_hypha_restore_pair_candidate_v2 kirin_hypha_get_paired_pre_locator \
              kirin_hypha_poll_record_display kirin_hypha_watch_vu_publish_batch \
              kirin_hypha_watch_vu_bind_realtime_clock kirin_hypha_watch_vu_stopped \
              kirin_hypha_publish_local_blind_pre_capture \
              kirin_hypha_read_local_blind_pre_capture \
              kirin_hypha_ack_local_blind_pre_capture \
              kirin_hypha_local_blind_pre_capture_was_consumed \
              kirin_hypha_retire_local_blind_pre_capture; do
  if ! grep -Eq "[[:space:]]T[[:space:]]_?${symbol}$" <<<"$FFI_SYMBOLS"; then
    echo "release gate missing defined C ABI symbol: $symbol" >&2
    exit 1
  fi
done
if grep -Eq '[[:space:]]_?kirin_hypha_test_' <<<"$FFI_SYMBOLS"; then
  echo "release archive contains a native test symbol" >&2
  exit 1
fi

}

phase_ffi() {
# These real-time filesystem suites are deliberately ignored by the normal cargo test command.
# Pin the inventory before running it so a renamed/deleted blocker test cannot disappear silently.
run assert_ignored_count parity 20
run assert_ignored_count pairing_candidates 6
run assert_ignored_count record_auxiliary_cuts 1
run assert_ignored_count record_loop_wrap 1
run assert_ignored_count record_stop_display 1
run assert_ignored_count pair_common_start 1
run assert_ignored_count pair_resume_after_bypass 1
run assert_ignored_count record_pass_end_slots 1
run assert_ignored_count record_offline_after_loop 1
run cargo test -p kirin_hypha_ffi --test parity --locked --features native-test-support -- --ignored --test-threads=1
run cargo test -p kirin_hypha_ffi --test pairing_candidates --locked --features native-test-support -- --ignored --test-threads=1
run cargo test -p kirin_hypha_ffi --test record_auxiliary_cuts --locked --features native-test-support -- --ignored --test-threads=1
run cargo test -p kirin_hypha_ffi --test record_loop_wrap --locked --features native-test-support -- --ignored --test-threads=1
run cargo test -p kirin_hypha_ffi --test record_stop_display --locked --features native-test-support -- --ignored --test-threads=1
run cargo test -p kirin_hypha_ffi --test pair_common_start --locked --features native-test-support -- --ignored --test-threads=1
run cargo test -p kirin_hypha_ffi --test pair_resume_after_bypass --locked --features native-test-support -- --ignored --test-threads=1
run cargo test -p kirin_hypha_ffi --test record_pass_end_slots --locked --features native-test-support -- --ignored --test-threads=1
run cargo test -p kirin_hypha_ffi --test record_offline_after_loop --locked --features native-test-support -- --ignored --test-threads=1
# The renamed idle-completion test is NOT ignored. Run it with its required feature.
run cargo test -p kirin_hypha_ffi --test idle_record_notice --locked --features native-test-support -- --test-threads=1

}

if [[ "$PHASE" == all ]]; then
  for phase in "${RELEASE_PHASES[@]}"; do "phase_$phase"; done
else
  "phase_$PHASE"
fi
if [[ "$PLAN" == false ]]; then echo "release source contract ($PHASE): PASS"; fi
