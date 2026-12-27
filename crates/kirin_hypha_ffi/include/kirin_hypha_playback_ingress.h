#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct KirinPlaybackIngress KirinPlaybackIngress;

typedef struct {
    int64_t project_frame;
    uint32_t frames, sample_rate, transport, position_valid, offline;
} KirinPlaybackObservation;

typedef struct {
    uint64_t finalized, incomplete, last_begin, last_end;
} KirinPlaybackIngressSummary;

/* Non-RT prepare. Unsupported geometry or unavailable worker returns null. */
KirinPlaybackIngress* kirin_playback_ingress_prepare(
    uint64_t source, uint64_t epoch, uint32_t channels, uint32_t max_frames);
/* Sole audio producer. Admission: 0 no PCM, 1 rejected, 2 whole callback. */
bool kirin_playback_ingress_observe(
    KirinPlaybackIngress*, KirinPlaybackObservation, uint8_t admission,
    const float* pcm, size_t samples);
/* Non-RT; requires quiescent audio producer and consumes the handle. */
bool kirin_playback_ingress_release(KirinPlaybackIngress*, KirinPlaybackIngressSummary*);

/* Slot lifecycle requires exclusive, non-RT ownership and quiescent callbacks.
 * Prepare refuses to replace a live epoch. Release clears the slot first. */
bool kirin_playback_ingress_prepare_slot(
    KirinPlaybackIngress**, uint64_t source, uint64_t epoch, uint32_t channels,
    uint32_t max_frames);
bool kirin_playback_ingress_release_slot(KirinPlaybackIngress**, KirinPlaybackIngressSummary*);

#ifdef __cplusplus
}
#endif
