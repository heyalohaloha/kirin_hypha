#pragma once
#include "kirin_hypha_ffi.h"
#include "kirin_hypha_w5.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Internal UI query: kind 0 TP, 1 loudness, 2 PSR, 3 SMPTE, 4 TwinTone. */
bool kirin_hypha_metric_rate_supported(uint32_t rate, uint8_t kind);

/* Display-only PSB, twenty 1.2 Bark groups spanning 0–24 Bark. Record is unchanged. */
typedef struct KirinPsbView {
    uint8_t status, has_data, is_delta, channels;
    uint32_t sample_rate, aperture_samples, reserved; /* Absolute run serial. Zero for delta or unknown. */
    int64_t presentation_end_samples, state_epoch_samples;
    double shares[20];
} KirinPsbView;

/* The age and successor belong to the same observation as the returned point. */
typedef struct { double age_ms; uint32_t waiting_run; } KirinAbsoluteHandoff;
uint8_t kirin_hypha_poll_run_typed(KirinHypha*, uint32_t, KirinAbsoluteBatch*, KirinPsbView*,
                                  KirinAbsoluteHandoff*, bool watch_sharp);
void kirin_hypha_watch_sharp_handoff(KirinHypha*, const KirinAbsoluteView*, uint32_t, KirinAbsoluteHandoff);

bool kirin_hypha_poll_psb(KirinHypha* handle, KirinPsbView* out);
uint8_t kirin_hypha_poll_psb_typed(KirinHypha* handle, uint32_t out_size, KirinPsbView* out);
/* Producer-owned session maximum, not GUI-observed playback-pass maximum. */
bool kirin_hypha_poll_meter_display(KirinHypha* handle, KirinWatchDisplay* out);

/* UI only. Retains the normalized shares, never dB; null withdraws. */
void kirin_hypha_watch_spectrum_psb(KirinHypha*, const KirinPsbView*, size_t);

/* Optional current exact TIME pair or independent current W5 LEVEL proof. */
void kirin_hypha_watch_time_pair_proof(KirinHypha*, bool live, uint8_t native_block,
    const KirinW5LevelDelta*, int64_t w5_endpoint, uint32_t pdc_samples);

typedef struct {
    uint64_t epoch, generation, run, first, last, observations;
    uint32_t rate;
    uint8_t channels, exact_timeline, reserved[2];
    double range[4][3], maximum_true_peak;
    uint64_t clip_events[2];
} KirinWatchRunSummaryV1;
void kirin_hypha_watch_run_summary(KirinHypha*, const KirinWatchRunSummaryV1*, size_t);

typedef struct {
    uint64_t reference_revision;
    double cue_zero_acum, needle_delta_acum;
} KirinWatchSharpNeedleV1;
void kirin_hypha_watch_time_sharp(KirinHypha*, const KirinPerceptualView*, const KirinAbsoluteView*,
    const KirinWatchSharpNeedleV1*, bool needle_mode);
void kirin_hypha_watch_time_sharp_in_run(KirinHypha*, const KirinPerceptualView*, const KirinAbsoluteView*,
    const KirinWatchSharpNeedleV1*, bool needle_mode, uint32_t absolute_run);

void kirin_hypha_watch_meter_detail(KirinHypha*, uint64_t epoch, uint64_t generation, uint64_t observed,
    uint8_t context, uint8_t scale, int8_t vu_zero, bool maximum, bool coverage_pending);

void kirin_hypha_watch_pre_needle(KirinHypha*, uint8_t face, uint8_t status, uint64_t revision, bool post,
    bool live, double display_pre_db, bool display_window_pending);

typedef struct {
    uint64_t revision;
    int64_t follow_sample;
    uint32_t follow_rate;
    uint8_t role, zero_scope, window, reserved;
    double zero_lufs, band[3], follow[2];
} KirinWatchReferenceLuDetailV1;
void kirin_hypha_watch_reference_lu_detail(KirinHypha*, const KirinWatchReferenceLuDetailV1*, size_t);

typedef struct {
    uint64_t revision, keys[5];
    int64_t cue_start, cue_end, song_end;
    double follow_offset_s;
    uint32_t sample_rate, a_window_blocks;
    uint8_t role, flags, measure_state, follow_mode;
    uint8_t view_names[3], view_ready[3], reserved[2];
} KirinWatchReferenceStateV1;
void kirin_hypha_watch_reference_state(KirinHypha*, const KirinWatchReferenceStateV1*, size_t);

typedef struct {
    uint64_t revision, handoff_attempt;
    double gain, peak_shortfall, range_shortfall, attenuation;
    uint8_t role, match_state, lower_state, handoff_source, handoff_phase, reserved[3];
} KirinWatchReferenceMatchV1;
void kirin_hypha_watch_reference_match(KirinHypha*, const KirinWatchReferenceMatchV1*, size_t);

typedef struct {
    uint64_t opaque_pre2, format_epoch;
    uint32_t rate;
    uint8_t channels, availability, placement, phase, reason, side, audio_qualified, format_state;
    uint8_t return_state, tail_proof, reserved[2];
} KirinWatchChainAbV1;
void kirin_hypha_watch_chain_ab(KirinHypha*, const KirinWatchChainAbV1*, size_t);

typedef struct {
    uint64_t revision, selected_key, audible_key, candidate_key;
    int64_t start, end;
    double confidence;
    uint32_t rate, candidate_rank, media_remaining_ms;
    uint8_t selection, alignment, auto_state, switching, whole_selection, media_state, content_match, reserved;
} KirinWatchReferenceVersionStateV1;
void kirin_hypha_watch_reference_version_state(KirinHypha*, const KirinWatchReferenceVersionStateV1*, size_t);

#ifdef __cplusplus
}
static_assert(sizeof(KirinPsbView) == 192, "PSB ABI drift");
#endif
