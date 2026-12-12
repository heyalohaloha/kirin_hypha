#ifndef KIRIN_HYPHA_MEASURE_SIGNAL_FFI_H
#define KIRIN_HYPHA_MEASURE_SIGNAL_FFI_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct KirinSignalPreRt KirinSignalPreRt;
typedef struct KirinSignalPostRt KirinSignalPostRt;
typedef struct KirinSignalTrialOwner KirinSignalTrialOwner;
/* Non-RT. Only a pre-authorized Rust owner can supply these ports.
   Keep that owner alive until every native callback borrower has quiesced. */
void kirin_hypha_signal_trial_destroy(KirinSignalTrialOwner *owner);
KirinSignalPreRt *kirin_hypha_signal_trial_pre(const KirinSignalTrialOwner *owner);
KirinSignalPostRt *kirin_hypha_signal_trial_post(const KirinSignalTrialOwner *owner);
void kirin_hypha_signal_trial_service(KirinSignalTrialOwner *owner);
uint8_t kirin_hypha_signal_trial_reclaimed(const KirinSignalTrialOwner *owner);
uint8_t kirin_hypha_signal_trial_ready(const KirinSignalTrialOwner *owner);
uint8_t kirin_hypha_signal_trial_start(KirinSignalTrialOwner *owner, uint64_t sequence, uint32_t deadline_ms);
void kirin_hypha_signal_trial_stop(KirinSignalTrialOwner *owner);
uint8_t kirin_hypha_signal_trial_release_tail(const KirinSignalTrialOwner *owner);
/* Wrapper AU=1,VST3=2,AAX=3. Precision 32/64.
   Transport: unknown=0, stopped=1, playing=2.
   recording/offline/bypassed: unknown=0, false=1, true=2.
   position_valid/peak_valid: 1 for observed facts.
   Clock source is the existing capture-clock enumeration. */
typedef struct KirinSignalRtFacts {
    uint64_t prepare_epoch, route_plan, route_prepare_epoch, exact_pair;
    uint64_t callback_ns, clock_id, clock_epoch, capture_offset;
    int64_t render_position, project_position;
    uint32_t rate_hz, buffer_frames, frames;
    float input_peak;
    uint8_t wrapper, precision, channels, transport, recording, offline, bypassed;
    uint8_t render_source, position_valid, peak_valid, output_reserved;
} KirinSignalRtFacts;
#define KIRIN_SIGNAL_RT_PASSIVE 0u
#define KIRIN_SIGNAL_RT_WROTE_OR_MUTED 1u
#define KIRIN_SIGNAL_RT_TAIL_ACTIVE 2u
#define KIRIN_SIGNAL_RT_INVALID_BUFFER 3u
/* OR-ed into full status only when POST accepted a real capture block. */
#define KIRIN_SIGNAL_RT_CAPTURED 4u
#define KIRIN_SIGNAL_RT_CONFIRMED_CLEAR 8u /* exact POST callback, not a tail or independent witness */
#define KIRIN_SIGNAL_RT_STATUS_MASK 3u
/* Serial callback only, original input and outputs are distinct live buffers.
   A null port passes through. Fault never grants existing POST mute release. */
void kirin_hypha_signal_pre_rt_invalidate(KirinSignalPreRt *port);
/* Internal, same serial PRE callback immediately after a real write. */
uint8_t kirin_hypha_signal_pre_rt_still_active(const KirinSignalPreRt *port);
void kirin_hypha_signal_post_rt_invalidate(KirinSignalPostRt *port);
uint8_t kirin_hypha_signal_pre_rt_block(
    KirinSignalPreRt *port, const KirinSignalRtFacts *facts, float *first, float *second,
    uint32_t *written_frames);
uint8_t kirin_hypha_signal_post_rt_block(
    KirinSignalPostRt *port, const KirinSignalRtFacts *facts,
    const float *original, float *first, float *second);
/* Double path clears/writes the actual doubles before returning a receipt. */
uint8_t kirin_hypha_signal_pre_rt_block_f64(
    KirinSignalPreRt *port, const KirinSignalRtFacts *facts, double *first, double *second,
    uint32_t *written_frames);
uint8_t kirin_hypha_signal_post_rt_block_f64(
    KirinSignalPostRt *port, const KirinSignalRtFacts *facts,
    const float *original, double *first, double *second);
#ifdef __cplusplus
}
#endif
#endif
