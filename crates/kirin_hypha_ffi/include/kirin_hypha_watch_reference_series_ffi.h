#ifndef KIRIN_HYPHA_WATCH_REFERENCE_SERIES_FFI_H
#define KIRIN_HYPHA_WATCH_REFERENCE_SERIES_FFI_H

#include "kirin_hypha_channels.h"
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Readable only for the call, on the existing message thread. Null/0 is absent.
 * Both setters: 1 accepted, 0 rejected/withdrawn, 2 explicit withdrawal. */
typedef struct { const uint8_t *bytes; size_t len; } KirinWatchRefText;
typedef struct {
    const double *centers_hz; const float *median_dbfs; size_t count;
} KirinWatchRefBalanceCurve;
typedef struct {
    KirinWatchRefText id, name;
    uint8_t number, is_target;
    double draw_gain_db;
    KirinWatchRefBalanceCurve curve;
} KirinWatchRefBalanceRow;
typedef struct { KirinWatchRefText id; uint8_t colour; } KirinWatchRefBalanceLine;
typedef struct {
    const double *centers_hz;
    const float *mean_dbfs, *low_dbfs, *high_dbfs;
    size_t band_count;
    uint8_t count, unmatched;
} KirinWatchRefBalanceShape;
typedef struct {
    uint64_t snapshot_revision;
    uint8_t all, drawing;
    KirinWatchRefBalanceCurve a;
    const KirinWatchRefBalanceRow *rows; size_t row_count;
    const KirinWatchRefBalanceLine *lines; size_t line_count;
    KirinWatchRefBalanceShape shape;
} KirinWatchReferenceBalanceV1;

typedef struct { const float *values; size_t count; } KirinWatchVersionSeries;
typedef struct { const double *values; size_t count; } KirinWatchVersionCenters;
typedef struct {
    int64_t begin, end_exclusive;
    uint32_t rate_hz;
    uint8_t present;
} KirinWatchVersionRange;
typedef struct {
    KirinWatchVersionSeries a, v;
    double a_p10, a_median, a_p90, v_p10, v_median, v_p90;
} KirinWatchVersionPair;
typedef struct {
    uint64_t snapshot_revision;
    uint8_t alignment, group, channels, level;
    uint32_t part, parts, offset, total_count;
    KirinWatchVersionRange pair_range, whole_selection;
    uint64_t source_total_frames;
    uint32_t source_rate_hz, source_frames_per_bin, pair_frames_per_tick;
    KirinWatchVersionCenters centers;
    const uint8_t *a_pass; size_t a_pass_count;
    const KirinWatchVersionPair *series; size_t series_count;
    double v_gain_db;
    double a_balance_dbfs[4], v_balance_dbfs[4];
    double a_blauert_db, v_blauert_db;
} KirinWatchReferenceVersionV1;

uint8_t kirin_hypha_watch_set_reference_balance(
    KirinHypha *, uint64_t reference_revision,
    const KirinWatchReferenceBalanceV1 *, size_t payload_bytes);
uint8_t kirin_hypha_watch_set_reference_version(
    KirinHypha *, uint64_t reference_revision,
    const KirinWatchReferenceVersionV1 *, size_t payload_bytes);

#ifdef __cplusplus
}
#endif
#endif
