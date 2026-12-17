#ifndef KIRIN_HYPHA_WATCH_REFERENCE_FFI_H
#define KIRIN_HYPHA_WATCH_REFERENCE_FFI_H

#include "kirin_hypha_channels.h"
#include "kirin_hypha_watch_reference_series_ffi.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Version 1. Borrowed for one message-thread call only, never from RT.
 * 0 rejected (previous content withdrawn), 1 accepted, 2 explicit withdrawal.
 * Withdrawal uses revision=0, payload=NULL, payload_bytes=0. */
typedef struct KirinWatchReferenceMetersV1 {
    uint8_t scope, level, side, channels;
    uint32_t sample_rate_hz;
    int64_t end_sample_exclusive;
    double lufs_s, lufs_i, true_peak, psr, crest;
    double vu_dbfs_300ms[2];
    double correlation, balance_db;
    uint8_t balance_state, field_observations;
    const uint8_t *field_density;
    size_t field_len;
    double mono_sum_db[32], mono_sum_approximate_below_hz;
    uint8_t spectrum_scope, spectrum_mode;
    const float *spectrum_primary_dbfs, *spectrum_side_dbfs;
    size_t spectrum_primary_count, spectrum_side_count;
} KirinWatchReferenceMetersV1;

uint8_t kirin_hypha_watch_set_reference_meters(
    KirinHypha *, uint64_t reference_revision,
    const KirinWatchReferenceMetersV1 *, size_t payload_bytes);

#ifdef __cplusplus
}
#endif
#endif
