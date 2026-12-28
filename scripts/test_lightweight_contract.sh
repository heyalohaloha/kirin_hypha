#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

PLAN=false
if [[ "${1:-}" == --plan && $# == 1 ]]; then PLAN=true
elif [[ $# != 0 ]]; then echo "unknown lightweight argument" >&2; exit 2; fi

run() {
  echo "==> $*"
  if [[ "$PLAN" == false ]]; then "$@"; fi
}

# This is the source-only contract shared by local verification, every CI event, and the
# full release-source gate. Keep it independent of JUCE builds, signing material, and hardware.
run cargo fmt --all -- --check
run node --test scripts/check_freq_baseline.test.mjs scripts/n1211_stopped_cpp_matrix.test.mjs scripts/n1212_stopped_rust_grid.test.mjs scripts/n1213_win_document_roundtrip.test.mjs scripts/n1214_idle_app_helper.test.mjs scripts/n1216_candidate_notes.test.mjs scripts/n1217_measure_origin_reader.test.mjs scripts/n1218_windows_app_capture_terminal.test.mjs scripts/n1219_failed_native_contracts.test.mjs scripts/n1220_vu_sender_cadence.test.mjs scripts/n1221_owner_close_order.test.mjs scripts/n1222_measure_format_notice.test.mjs scripts/windows/installer_moduleinfo_version.test.mjs scripts/n1225_vst_stopped_notice.test.mjs scripts/n1226_signal_aax_product_notice.test.mjs scripts/n1227_u07_capture_receipt_coverage.test.mjs scripts/n1228_stopped_all_buffer_scope.test.mjs scripts/n1229_device_buffer_menu_scope.test.mjs scripts/n1230_windows_cpp_portability.test.mjs scripts/n1231_aax_preparation_reason.test.mjs scripts/n1232_measure_buffer_origin_compat.test.mjs scripts/n1233_stopped_idle_preflight.test.mjs scripts/n1234_stopped_buffer_manual_copy.test.mjs scripts/n1236_auto_result_scope.test.mjs scripts/n1237_spectrum_wait_budget.test.mjs scripts/n1211_stopped_lifecycle.test.mjs scripts/n1244_ableton_host_status_notice.test.mjs scripts/n1245_bitwig_host_status_notice.test.mjs scripts/u07q/qualification_review_preview.test.mjs scripts/n1251_post_clear_without_pre_permission.test.mjs scripts/n1252_u07q_relative_review_contract.test.mjs scripts/n1253_reaper_product_clock_preserves_proof.test.mjs scripts/n1254_reaper_current_measure_help.test.mjs scripts/n1255_logic_current_measure_help.test.mjs scripts/n1306_public_claims.test.mjs
run node --test scripts/check_platform_header_boundary.test.mjs
run node --test scripts/vu_dispatch.test.mjs
run node --test scripts/check_app_a_return_reason.test.mjs scripts/check_cubase_mac_output_only.test.mjs scripts/check_n1114_owned_pilot_observation.test.mjs scripts/check_n864_signal_action_source.test.mjs scripts/check_n873_compact_measure_action.test.mjs scripts/n1479_legacy_selector_revision.test.mjs scripts/n851_measure_status_copy.test.mjs
run node scripts/check_platform_header_boundary.mjs
run node --test scripts/structural_repair_detection.test.mjs scripts/watch_snapshot_runtime.test.mjs
run node --test scripts/native_storage_guard.test.mjs scripts/native_path_budget.test.mjs
run node --test scripts/pluginval_archive.test.mjs
run node --test scripts/check_typography_source.test.mjs
run node scripts/check_typography_source.mjs
run node --test scripts/check_screen_text.test.mjs
run node --test scripts/check_manual_bold_names.test.mjs
# Ordinary bilingual copy/AX consistency; keep the actual clang probe for the dedicated Mac check.
run node --test --test-name-pattern='^(JA and EN strings|APP:|MEASURE:|SIGNAL selector:)' scripts/check_n1606_accessible_next_action.test.mjs
run node --test scripts/readability_fixes_text.test.mjs
run node --test --test-name-pattern='^N160[123467]:' scripts/hn_n1601_1607_display_docs.test.mjs
run node scripts/check_screen_text.mjs
run node --test scripts/check_japanese_ui_words.test.mjs
run node scripts/check_japanese_ui_words.mjs
run node --test scripts/check_unavailable_reasons.test.mjs
run node scripts/check_unavailable_reasons.mjs
run node --test scripts/check_native_test_inventory.test.mjs
run node --test scripts/check_n1111_stopped_cadence_registry_entry.test.mjs scripts/check_n1114_owned_pilot_observation.test.mjs
run node scripts/tests/n1133_stopped_arm.mjs
run node juce_shell/tests/n1128ControlObservationTimestamp.mjs
run node juce_shell/tests/n1157StoppedAllConfirmedBuffer.mjs
run node --test scripts/check_n871_isolated_contract_inventory.test.mjs scripts/check_measure_save_requires_receipt.test.mjs scripts/measure_signal_menu_resume_source.test.mjs scripts/check_reference_cue_rate_reason.test.mjs scripts/check_studio_bypass_live_processing.test.mjs scripts/measure_notice_error_row.test.mjs scripts/check_restored_named_pre_choice.test.mjs
run node --test scripts/check_app_visible_menu_name.test.mjs scripts/check_measure_pending_open_reason.test.mjs scripts/check_n862_auto_action_width.test.mjs scripts/check_n869_stopped_help_and_blind_layout.test.mjs scripts/measure_auto_menu_source.test.mjs scripts/measure_stopped_setup_guidance.test.mjs scripts/meter_material_wiring.test.mjs
run node --test scripts/ci_build_structure.test.mjs scripts/check_native_shards.test.mjs scripts/ci_scope.test.mjs scripts/ci_labels_cache.test.mjs
run node --test scripts/native_test_libraries.test.mjs
run node --test scripts/analyze_chain_trace.test.mjs
run node --test scripts/listen_text_inventory.test.mjs
run node --test scripts/manual_shortcut_guidance.test.mjs
# Normal operation and bilingual guide text; never select the old review tree.
run env OLD=0 node --test scripts/check_n1607_live_manual.test.mjs juce_shell/tests/isolated/ReferenceAppEndManualContract.test.mjs
# Ordinary APP display and stopped Measure result wording.
run node --test scripts/check_n1596_app_lifecycle_layout_contract.test.mjs scripts/check_n1596_app_status_copy.test.mjs scripts/check_n1599_stopped_auto_return_copy.test.mjs
run env OLD=0 node --test juce_shell/tests/isolated/ReferenceOrdinaryResumeManual.test.mjs
run node --test scripts/hypha_workflow_discovery.test.mjs
run node --test scripts/build_hypha.test.mjs scripts/macos_build_parallel.test.mjs scripts/macos_adhoc_sign.test.mjs
run node --test scripts/ls_release/windows_promotion.test.mjs scripts/ls_release/windows_delivery_bind.test.mjs
run node --test scripts/ls_release/reconcile_recovery.test.mjs scripts/ls_release/reconcile_override.test.mjs scripts/ls_release/reconcile_ls.test.mjs scripts/ls_release/reconcile_cli.test.mjs
run node --test scripts/ls_release/pkg_staple.test.mjs scripts/ls_release/pkg_context.test.mjs scripts/ls_release/pkg_release_recovery.test.mjs
run node --test scripts/acceptance/aax_swap_preflight.test.mjs scripts/acceptance/aax_swap_hash_interop.test.mjs
run node --test scripts/acceptance/aax_swap_shell.test.mjs scripts/acceptance/aax_swap_session.test.mjs scripts/acceptance/aax_swap_command.test.mjs scripts/acceptance/aax_swap_transport.test.mjs scripts/acceptance/aax_swap.test.mjs
run env PYTHONDONTWRITEBYTECODE=1 python3 scripts/acceptance/aax_swap_source_test.py
run env PYTHONDONTWRITEBYTECODE=1 python3 scripts/acceptance/macos_install_compare_test.py
run node --test scripts/acceptance/chain_trace_window.test.mjs scripts/acceptance/host_preflight.test.mjs
run node --test scripts/acceptance/acceptance_tools.test.mjs scripts/acceptance/reaper_run.test.mjs scripts/acceptance/reaper_operation_log.test.mjs scripts/acceptance/reaper_record_quality.test.mjs scripts/acceptance/reaper_capture_binding.test.mjs scripts/acceptance/reaper_policy.test.mjs scripts/acceptance/reaper_private_acl.test.mjs scripts/acceptance/reaper_audit_regression.test.mjs
run node --test scripts/ls_release/ls_api_readback.test.mjs scripts/ls_release/hypha_release_ls.test.mjs scripts/ls_release/release_preflight.test.mjs scripts/ls_release/release_preflight_inputs.test.mjs
run node --test scripts/ls_release/hypha_release_criteria.test.mjs scripts/ls_release/hypha_release_criteria_rows.test.mjs scripts/ls_release/hypha_release_light_policy.test.mjs scripts/ls_release/hypha_release_light_evidence.test.mjs scripts/ls_release/aax_pace_receipt.test.mjs scripts/ls_release/release_scope.test.mjs
run node --test scripts/release_hypha.test.mjs scripts/ls_release/release_stage_order.test.mjs scripts/ls_release/publication_input.test.mjs scripts/release_juce_init.test.mjs scripts/ls_release/hypha_release_hp.test.mjs scripts/ls_release/github_budget_policy.test.mjs scripts/ls_release/hypha_hp_preview.test.mjs scripts/ls_release/hypha_release_github.test.mjs
run node --test scripts/provenance/*.test.mjs
run node --test scripts/n1175_spectrum_idle_reset.test.mjs scripts/check_removed_record_controls.test.mjs scripts/n1176_manual_host_feature_index.test.mjs juce_shell/tests/n1189MeasureScratchAuditRoot.test.mjs
run node --test scripts/ls_release/release_source_identity.test.mjs
run bash scripts/test_source_line_budget.sh
run bash scripts/check_source_line_budget.sh
# Tests wait for notifications or follow audio time; short sleeps only shrink (CI stretches them).
run node --test scripts/check_test_sleep_budget.test.mjs
run node --test scripts/v392p.test.mjs
run node --test scripts/hypha_exit_lifetime.test.mjs
run node --test scripts/check_app_post_lifecycle.test.mjs
run node --test scripts/check_app_prepared_format.test.mjs
run node --test scripts/check_app_a_return_reason.test.mjs
run node --test scripts/check_app_start.test.mjs scripts/check_os_requirement_text.test.mjs
run node scripts/check_test_sleep_budget.mjs
run node --test scripts/check_perf_budget.test.mjs
run node scripts/check_perf_budget.mjs
# Public text: what a change adds and its commit messages carry no internal records.
run node --test scripts/check_public_text.test.mjs
run node scripts/check_public_text.mjs
# The shell scripts also run under macOS's /bin/bash 3.2, which stops on an empty array under set -u.
if [[ -x /bin/bash ]]; then
  run /bin/bash scripts/test_source_line_budget.sh
  run /bin/bash scripts/check_source_line_budget.sh
fi
run bash scripts/test_juce_patch_state.sh

run node --test scripts/check_public_environment.test.mjs
run node scripts/check_public_environment.mjs

run node --test scripts/hypha_measure_five_host_contract.test.mjs
# Additional source-only contracts; independent files and no native execution.
run node --test scripts/check_n1706_comparison_state.test.mjs scripts/check_n1725_measure_navigation_guard.test.mjs scripts/metric_chain_service.test.mjs scripts/n856_normal_host_surface.test.mjs scripts/w2_h737_scope_scan.test.mjs scripts/w2_h752_b_inventory_once.test.mjs scripts/w2_h799_hold_entry.test.mjs scripts/app_failure_manual_coverage.test.mjs scripts/check_candidate_return_manual.test.mjs scripts/check_held_format_lock_scope.test.mjs scripts/check_measure_stop_manual_coverage.test.mjs scripts/check_macos_stopped_observation_boundary.test.mjs scripts/auto_comparison_provenance_source.test.mjs scripts/auto_current_and_historical_view_source.test.mjs scripts/check_menu_japanese_face.test.mjs scripts/auto_current_item_contract.test.mjs
run node --test juce_shell/tests/n1123ManualAndReleaseCopy.mjs juce_shell/tests/n1131ReleaseStoppedVsPlaybackDocs.mjs

if [[ "$PLAN" == false ]]; then echo "lightweight source contract: PASS"; fi
