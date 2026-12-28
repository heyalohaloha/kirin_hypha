#ifndef KIRIN_HYPHA_MEASURE_DISPLAY_FFI_H
#define KIRIN_HYPHA_MEASURE_DISPLAY_FFI_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
/* C / C++ shell が Rust ABI の数値を直書きしないための共有状態契約. */
typedef struct KirinMeasureDisplayOwner KirinMeasureDisplayOwner;
/* Non-RT POST processor only. No transport, capture, chooser, or meter polling. */
KirinMeasureDisplayOwner *kirin_hypha_measure_display_owner_create(void);
void kirin_hypha_measure_display_owner_destroy(KirinMeasureDisplayOwner *owner);
void kirin_hypha_measure_display_owner_service(KirinMeasureDisplayOwner *owner);
/* Local owner status only: never capture/output authority or a published result. */
#define KIRIN_MEASURE_VIEW_UNKNOWN   0u
#define KIRIN_MEASURE_VIEW_IDLE      1u
#define KIRIN_MEASURE_VIEW_PENDING   2u
#define KIRIN_MEASURE_VIEW_STOPPING  3u
#define KIRIN_MEASURE_VIEW_PARTIAL   4u
#define KIRIN_MEASURE_VIEW_CANCELLED 5u
#define KIRIN_MEASURE_VIEW_FAILED    6u
#define KIRIN_MEASURE_VIEW_READY     7u
uint8_t kirin_hypha_measure_display_owner_state(const KirinMeasureDisplayOwner *owner);
/* Expected minutes of an AUTO list (0 quick, 1 full). Label text only. */
uint32_t kirin_hypha_auto_plan_minutes(uint32_t plan);
/* POST UI only. Exact paired momentary LUFS; no Start/Stop or playback authority. */
#define KIRIN_MEASURE_SOUND_UNAVAILABLE 0u
#define KIRIN_MEASURE_SOUND_NO_PAIR 1u
#define KIRIN_MEASURE_SOUND_NO_ALIGNED_LOUDNESS 2u
#define KIRIN_MEASURE_SOUND_READY 3u
#define KIRIN_MEASURE_SOUND_POINTS 64u
typedef struct KirinMeasureSoundPoint {
    double seconds_before_cutoff, pre_lufs_m, post_lufs_m, delta_lu;
} KirinMeasureSoundPoint;
typedef struct KirinMeasureSoundView {
    uint32_t count;
    KirinMeasureSoundPoint points[KIRIN_MEASURE_SOUND_POINTS];
} KirinMeasureSoundView;
typedef struct KirinHypha KirinHypha;
uint8_t kirin_hypha_poll_measure_sound(const KirinHypha *handle,
                                      size_t out_size, KirinMeasureSoundView *out);
/* Optional SOUND destination for the same proved observation. No file IO.
   Host strings are borrowed for this call only. accepted is meaningful only on READY. */
typedef struct KirinMeasureSoundHost {
    const char *version, *daw;
    uint32_t wrapper, buffer_frames, sample_rate, accepted;
} KirinMeasureSoundHost;
uint8_t kirin_hypha_poll_measure_sound_result(const KirinHypha *handle, size_t out_size,
    KirinMeasureSoundView *out, KirinMeasureDisplayOwner *owner, KirinMeasureSoundHost *host);
uint8_t kirin_hypha_poll_measure_sound_result_typed(const KirinHypha *handle, size_t out_size,
    KirinMeasureSoundView *out, KirinMeasureDisplayOwner *owner, KirinMeasureSoundHost *host, uint8_t *state_out);
/* POST message thread only. No result becomes admitted by opening the overlay. */
#define KIRIN_MEASURE_AB_UNAVAILABLE 0u
#define KIRIN_MEASURE_AB_READY 1u
#define KIRIN_MEASURE_AB_MISSING_A 2u
#define KIRIN_MEASURE_AB_MISSING_B 3u
#define KIRIN_MEASURE_AB_DIFFERENT_PLAN 4u
#define KIRIN_MEASURE_AB_NO_CURVE 5u
#define KIRIN_MEASURE_AB_TOO_MANY_POINTS 6u
#define KIRIN_MEASURE_AB_SLOT_A 1u
#define KIRIN_MEASURE_AB_SLOT_B 2u
#define KIRIN_MEASURE_AB_POINTS 512u
#define KIRIN_MEASURE_AB_LABEL_BYTES 512u
typedef struct KirinMeasureAbPoint {
    double hz, db;
    uint32_t join_previous;
} KirinMeasureAbPoint;
enum { KIRIN_MEASURE_HARMONIC_ORDERS = 8 };
typedef struct KirinMeasureHarmonicSeries {
    uint32_t measured_mask;
    double dbc[KIRIN_MEASURE_HARMONIC_ORDERS];
} KirinMeasureHarmonicSeries;

typedef struct KirinMeasureAbView {
    uint32_t a_count, b_count, current_count, a_label_len, b_label_len;
    uint8_t a_label[KIRIN_MEASURE_AB_LABEL_BYTES], b_label[KIRIN_MEASURE_AB_LABEL_BYTES];
    KirinMeasureAbPoint current[KIRIN_MEASURE_AB_POINTS];
    KirinMeasureAbPoint a[KIRIN_MEASURE_AB_POINTS], b[KIRIN_MEASURE_AB_POINTS];
    KirinMeasureHarmonicSeries current_harmonics, a_harmonics, b_harmonics;
} KirinMeasureAbView;
uint64_t kirin_hypha_measure_ab_response_token(KirinMeasureDisplayOwner *owner);
uint8_t kirin_hypha_measure_ab_pin_response(KirinMeasureDisplayOwner *owner,
                                           uint64_t token, uint8_t slot);
uint8_t kirin_hypha_measure_ab_response_view(const KirinMeasureDisplayOwner *owner,
                                            size_t out_size, KirinMeasureAbView *out);
/* U31: explicit local export only. Prepared bytes die with the accepted result. */
#define KIRIN_MEASURE_FILE_STALE 0u
#define KIRIN_MEASURE_FILE_WRITTEN 1u
#define KIRIN_MEASURE_FILE_IO_FAILED 2u
#define KIRIN_MEASURE_FILE_JSON_ONLY 3u /* AUTO only; CSV was not published. */
typedef uint8_t (*KirinMeasureLocalWriter)(void *destination, const uint8_t *bytes, size_t len);
uint64_t kirin_hypha_measure_file_presentation(KirinMeasureDisplayOwner *owner);
uint64_t kirin_hypha_measure_file_presentation_for_mode(KirinMeasureDisplayOwner *owner, uint8_t mode);
uint64_t kirin_hypha_measure_result_time_ms(KirinMeasureDisplayOwner *owner, uint64_t presentation);
uint64_t kirin_hypha_measure_file_prepare(KirinMeasureDisplayOwner *owner, uint64_t presentation);
/* No chooser unless PREPARED with a non-zero request. Output is zero otherwise. */
#define KIRIN_MEASURE_FILE_PREPARED 1u
#define KIRIN_MEASURE_FILE_TOO_LARGE 2u
#define KIRIN_MEASURE_FILE_PREPARE_FAILED 3u
uint8_t kirin_hypha_measure_file_prepare_checked(KirinMeasureDisplayOwner *owner,
                                                 uint64_t presentation, uint64_t *request_out);
uint8_t kirin_hypha_measure_file_cancel(KirinMeasureDisplayOwner *owner, uint64_t request_id);
uint8_t kirin_hypha_measure_file_write(KirinMeasureDisplayOwner *owner, uint64_t request_id,
                                       KirinMeasureLocalWriter writer, void *destination);
#ifdef __cplusplus
}
#endif
#endif
