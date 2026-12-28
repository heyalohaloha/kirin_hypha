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
/* The user's explicit Stop only; every other withdrawal uses trial_stop. */
void kirin_hypha_signal_trial_user_stop(KirinSignalTrialOwner *owner);
/* Why Rust ended this take on its own, as ProductWaitCause.h's Cause; 0 if it did not. */
uint8_t kirin_hypha_signal_trial_end_cause(const KirinSignalTrialOwner *owner);
uint8_t kirin_hypha_signal_trial_missing_return(const KirinSignalTrialOwner *owner);
uint8_t kirin_hypha_signal_trial_pre_stopped(const KirinSignalTrialOwner *owner);
uint8_t kirin_hypha_signal_trial_release_tail(const KirinSignalTrialOwner *owner);
/* Whether the user may restore the output now: not while PRE may still sound. */
uint8_t kirin_hypha_signal_trial_may_release(const KirinSignalTrialOwner *owner);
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
uint8_t kirin_hypha_signal_post_rt_release_only(KirinSignalPostRt *port, uint32_t frames);
/* Before the block for which post_hold_starts_block said 1: the command ends. */
void kirin_hypha_signal_post_rt_end(KirinSignalPostRt *port);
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
/* Same serial POST callback, right after its block. Non-zero only when that
   block released the command (bit 3: another take may follow; bits 8 and up:
   frames the speakers must stay muted). */
uint32_t kirin_hypha_signal_post_rt_released(const KirinSignalPostRt *port);
/* One per POST endpoint, outliving every trial. block returns 1 to clear an
   output that no command mutes. Destroy after the callbacks have quiesced.
   Off the audio thread. now_ns is the clock of the callbacks. */
typedef struct KirinPostHold KirinPostHold;
/* POST non-RT registry: PRE of exactly this run is silent for good. */
uint8_t kirin_hypha_post_hold_prove_pre_gone(uint64_t run);
KirinPostHold *kirin_hypha_post_hold_create(uint64_t now_ns);
void kirin_hypha_post_hold_destroy(KirinPostHold *hold, uint64_t now_ns);
/* First in every POST callback; frames is 0 if it has no output, also without a
   channel: then nothing changes. 1 if the command of this run (0: none) has to
   end before the block; 0 if it goes on, or never muted this output. */
uint8_t kirin_hypha_post_hold_starts_block(const KirinPostHold *hold, uint64_t now_ns, uint8_t playing,
    uint32_t frames, uint64_t action, uint64_t run);
/* input_peak: of the original input, NaN if none was readable. rising: an earlier return has not reached the full level yet. */
uint8_t kirin_hypha_post_hold_block(const KirinPostHold *hold, uint64_t now_ns, uint8_t playing, uint32_t rate, uint32_t frames,
    float input_peak, uint8_t rising, uint8_t muted, uint32_t release, uint64_t action, uint64_t run); /* 1 clear, 2 pass rising from zero */
/* Message thread: nothing is published, so no next take will follow. */
void kirin_hypha_post_hold_end_bridge(const KirinPostHold *hold);
/* The user's press, message thread: first note what it can mean, then release
   exactly that. 0 if nothing was muted. */
void kirin_hypha_post_hold_note_seen(const KirinPostHold *hold);
uint8_t kirin_hypha_post_hold_release(const KirinPostHold *hold);
/* 0, 16 while anything mutes this POST, 48 if 4 s of playing end all of it. */
uint32_t kirin_hypha_post_hold_inherited(const KirinPostHold *hold);
#ifdef __cplusplus
}
#endif
#endif
