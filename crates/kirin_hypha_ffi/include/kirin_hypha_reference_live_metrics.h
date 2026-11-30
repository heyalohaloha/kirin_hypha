#ifndef KIRIN_HYPHA_REFERENCE_LIVE_METRICS_H
#define KIRIN_HYPHA_REFERENCE_LIVE_METRICS_H
#include <stdbool.h>
#include "kirin_hypha_channels.h"
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* One native Session observation. NaN is missing. No audio or Record changes.
 * In POST, a metric with a confirmed pair carries own and PRE values of the one newest 100 ms
 * boundary that PRE and POST published (at most one second old); observed_frames stays the
 * current observation. Without a confirmed pair own is the current value and PRE is missing.
 * False leaves output untouched; callers must not extend an old value's lifetime.
 * UI/non-RT thread only. */
#define KIRIN_REFERENCE_LIVE_METRIC_ABI_VERSION 2u
#define KIRIN_REFERENCE_COMPARISON_NONE 0u
#define KIRIN_REFERENCE_COMPARISON_WINDOW_PENDING 1u
#define KIRIN_REFERENCE_COMPARISON_OTHER 2u
typedef struct {
    uint32_t version, struct_size, sample_rate, channels;
    uint64_t measurement_epoch, generation, observed_frames;
    double own_crest_db, own_psr_db, pre_crest_db, pre_psr_db;
    uint32_t valid_mask; /* bits 0..3 in the double field order */
    uint32_t comparison_reason; /* presentation-only; no sharing/state change */
} KirinReferenceLiveMetricFrame;
bool kirin_hypha_poll_reference_live_metrics(KirinHypha*, KirinReferenceLiveMetricFrame*);
#ifdef __cplusplus
}
static_assert(sizeof(KirinReferenceLiveMetricFrame) == 80, "Reference live frame ABI");
static_assert(offsetof(KirinReferenceLiveMetricFrame, own_crest_db) == 40, "Reference live offset");
static_assert(offsetof(KirinReferenceLiveMetricFrame, comparison_reason) == 76, "Reference reason offset");
#endif
#endif
