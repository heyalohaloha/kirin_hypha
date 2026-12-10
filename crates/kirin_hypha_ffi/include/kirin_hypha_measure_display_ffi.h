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
#ifdef __cplusplus
}
#endif
#endif
