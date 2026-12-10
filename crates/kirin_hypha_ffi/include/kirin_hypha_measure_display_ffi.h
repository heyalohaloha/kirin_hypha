#ifndef KIRIN_HYPHA_MEASURE_DISPLAY_FFI_H
#define KIRIN_HYPHA_MEASURE_DISPLAY_FFI_H
#include <stdint.h>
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
#ifdef __cplusplus
}
#endif
#endif
