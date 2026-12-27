#!/usr/bin/env python3
"""Compare each archived Cargo --ignored --list output against the exact case names.
This inventory does not execute tests, count a test as passed, or replace runtime results.
Usage: python3 scripts/qa_check_ffi_ignored_inventory.py PARITY-LIST PAIRING-CANDIDATES-LIST
"""
from collections import Counter
from pathlib import Path
import re, sys

CASES = {'parity': ['b118_drop_after_measure_restart_no_uaf', 'b118_measure_restart_recovers_via_watchdog', 'b127_engine_allows_record_under_cap', 'b127_engine_caps_at_twelve_and_notifies', 'b127_engine_counts_pairings_not_markers', 'b127_record_reclaims_bounded_stale_leases_before_cap', 'b127_reservation_released_on_drop', 'b127_reservation_released_on_stop', 'b140_inactive_record_latches_pre_for_delta_after_audio', 'capstone_paired_record_output_and_linkage', 'double_record_preserves_linkage', 'storage_failure_leaves_post_in_watch_and_allows_retry', 'load_license_reads_identity_json', 'post_record_acked_by_colocated_pre', 'post_mark_survives_flush_and_close_with_wav_sample_position', 'post_writes_delta_against_colocated_pre', 'pre_direct_record_without_pair_does_not_write_plugin_data_json', 'session_finalize_ffi_matches_direct_engine', 'set_identity_direct_record_does_not_create_annotation_target', 'two_post_instances_converge_on_one_shelf'], 'pairing_candidates': ['juce_candidate_abi_bridges_split_shell_claims', 'local_blind_handshake::exact_unnamed_pair_completes_the_local_blind_request_handshake', 'restored_pair_target_after_enable_updates_post_watch_json', 'restored_pair_target_before_enable_is_written_to_post_watch_json', 'restored_pre_name_after_enable_updates_pre_watch_json', 'restored_pre_name_before_enable_is_written_to_pre_watch_json']}
def issues(suite, txt):
    counts=Counter(m.group(1) for m in re.finditer(r'^([A-Za-z0-9_:]+): test\s*$', txt, re.M))
    expected=set(CASES[suite])
    return (sorted(expected-set(counts)),sorted(set(counts)-expected),sorted(k for k,v in counts.items() if v!=1))

if __name__ == '__main__':
    if len(sys.argv)!=3: sys.exit('supply both --ignored --list captures, separately')
    failed=False
    for suite,path in zip(('parity','pairing_candidates'),sys.argv[1:]):
        absent,extra,repeated=issues(suite,Path(path).read_text())
        if absent or extra or repeated:
            print(suite,'missing=',absent,'extra=',extra,'duplicate=',repeated); failed=True
    sys.exit(int(failed))
