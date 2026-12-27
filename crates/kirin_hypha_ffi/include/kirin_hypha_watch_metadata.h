#ifndef KIRIN_HYPHA_WATCH_METADATA_H
#define KIRIN_HYPHA_WATCH_METADATA_H
#include "kirin_hypha_ffi.h"
#include "kirin_hypha_watch_reference_ffi.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Register once before playback. This legacy clock is only called by non-audio workers. */
void kirin_hypha_watch_vu_bind_clock(const KirinHypha* handle, uint64_t (*clock)(void));
/* Alternative registration for a concurrent, RT-safe monotonic clock. The tap
 * reads it once per publication. Same clock as started_ns, no allocation or IO. */
void kirin_hypha_watch_vu_bind_realtime_clock(const KirinHypha* handle, uint64_t (*clock)(void));
uint8_t kirin_hypha_watch_vu_wanted(const KirinHypha* handle);
/* Realtime inactive callback with an affirmative host stop. Never for a gap,
 * bypass, missing clock, offline render, format hold or invalid measurement. */
void kirin_hypha_watch_vu_stopped(const KirinHypha* handle, uint64_t started_ns);
void kirin_hypha_watch_vu_publish(const KirinHypha* handle, uint64_t started_ns, uint8_t channels,
                                double left, double right, double left_velocity, double right_velocity, double ahead_seconds);
#define KIRIN_HYPHA_VU_BATCH_POINTS 8
/* Same callback as publish. Each five packed int32 values are [ahead_us, L/R*10000, L/R velocity*100].
 * batch_started_ns is the origin for the points. count counts points, at most 8; no pointer retention. */
void kirin_hypha_watch_vu_publish_batch(const KirinHypha* handle, uint64_t started_ns, uint8_t channels,
    double left, double right, double left_velocity, double right_velocity, double ahead_seconds,
    uint64_t batch_started_ns, const int32_t* points, uint8_t count);
#define KIRIN_HYPHA_VU_CHECKPOINT_COUNT 49
typedef int32_t KirinWatchVu49Points[KIRIN_HYPHA_VU_CHECKPOINT_COUNT][5];
typedef int32_t KirinWatchVu49End[4];
/* Audio Thread only; the engine must remain live. Copies one render callback's 49 measured
 * points and a separate end state. No presentation proof; do not substitute a render position.
 * Null points/end or invalid geometry clears the producer slot for this callback.
 * Call before the unchanged v1 publication; the engine does not retain either pointer. */
void kirin_hypha_watch_vu_publish_checkpoints(const KirinHypha* handle, uint64_t generation,
    uint64_t callback_ns, uint64_t first_frame, uint32_t frames, uint32_t rate, uint8_t channels,
    const KirinWatchVu49Points* points, const KirinWatchVu49End* end);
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
