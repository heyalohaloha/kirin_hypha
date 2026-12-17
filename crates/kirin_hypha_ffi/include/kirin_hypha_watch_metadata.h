#ifndef KIRIN_HYPHA_WATCH_METADATA_H
#define KIRIN_HYPHA_WATCH_METADATA_H
#include "kirin_hypha_ffi.h"
#include "kirin_hypha_watch_reference_ffi.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Local Watch VU: clock registration non-audio; the other two are atomic-only Audio Thread calls. */
void kirin_hypha_watch_vu_bind_clock(const KirinHypha* handle, uint64_t (*clock)(void));
uint8_t kirin_hypha_watch_vu_wanted(const KirinHypha* handle);
void kirin_hypha_watch_vu_publish(const KirinHypha* handle, uint64_t started_ns, uint8_t channels,
                                double left, double right, double left_velocity, double right_velocity, double ahead_seconds);
/* Message thread only. The caller serializes the live handle against retirement. */
void kirin_hypha_watch_set_track(KirinHypha* handle, const uint8_t* bytes, size_t len);
/* Local non-audio preference. 0 (or unknown)=absent, 1=track, 2=2mix. */
void kirin_hypha_watch_set_measurement(KirinHypha* handle, uint8_t code);
/* Non-audio host format path only. Keeps the visible window and permission unchanged. */
void kirin_hypha_watch_retire_format_observations(KirinHypha* handle);
/* Non-audio, local producer only. Revision 0 retires the observation.
 * Window 0=M, 1=S, 2=I; zero 0=no song, 1=no value, 2=ready.
 * UTF-8 label is at most 320 bytes; use NaN for unavailable values. */
void kirin_hypha_watch_set_reference_lu(KirinHypha* handle, uint8_t window, uint8_t zero,
                                        double delta_lu, double zero_lufs, uint64_t revision,
                                        const uint8_t* label, size_t len);
/* Local C-view snapshot only: 37 values, NaN means absent. Scope 1=cue, 2=song;
 * level 1=matched, 2=original. Null values or revision 0 retire the field. */
void kirin_hypha_watch_set_reference_compare(KirinHypha* handle, uint64_t revision,
    uint8_t scope, uint8_t level, const double* values, size_t len);
void kirin_hypha_watch_set_view(KirinHypha* handle, uint64_t opened_ms,
                               uint8_t domain, uint8_t page, uint8_t target, uint8_t range);
/* Cause 0=host, 1=local user, 2=restore. Request cause is never accepted here. */
void kirin_hypha_watch_set_link_window(KirinHypha* handle, uint64_t opened_ms, uint64_t touched_ms,
                                     uint8_t domain, uint8_t page, uint8_t target, uint8_t range,
                                     uint8_t cause, uint8_t blind);
#define KIRIN_HYPHA_WATCH_REQUEST_V1 1
#define KIRIN_HYPHA_WATCH_SHARED_PERMISSION_READER 1
/* Callback reads the existing shared preference on the non-audio writer. It must outlive the handle.
 * Only 1 confirms explicit ON. Binding alone does not enable reverse requests. */
void kirin_hypha_watch_bind_shared_permission(KirinHypha* handle, uint8_t (*read)(void));
typedef struct KirinWatchRequest {
    uint64_t ticket;
    uint8_t domain, page, target, time_range;
    uint8_t reserved[4];
} KirinWatchRequest;
/* Engine-local, default off. An opened time of 0 retires only the exact window ID. */
void kirin_hypha_watch_set_accepts(KirinHypha* handle, uint8_t on);
void kirin_hypha_watch_bind_request_window(KirinHypha* handle, uint64_t window_id, uint64_t opened_ms);
uint8_t kirin_hypha_watch_take_request(KirinHypha* handle, uint64_t window_id, KirinWatchRequest* out);
uint8_t kirin_hypha_watch_ack_request(KirinHypha* handle, uint64_t window_id, uint64_t ticket, uint8_t code);
uint8_t kirin_hypha_watch_applied_request(KirinHypha* handle, uint64_t window_id, uint64_t ticket,
                                         uint64_t opened_ms, uint64_t touched_ms,
                                         uint8_t domain, uint8_t page, uint8_t target, uint8_t range);
#ifdef __cplusplus
}
#endif
#endif
