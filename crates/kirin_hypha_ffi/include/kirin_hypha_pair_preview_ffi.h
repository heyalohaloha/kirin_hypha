#ifndef KIRIN_HYPHA_PAIR_PREVIEW_FFI_H
#define KIRIN_HYPHA_PAIR_PREVIEW_FFI_H
#include "kirin_hypha_ffi.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct KirinPairPreview KirinPairPreview;
typedef struct KirinPairPreviewValue {
    uint64_t generation;
    uint8_t complete;
    uint8_t has_single;
    KirinPreCandidate candidate;
} KirinPairPreviewValue;
enum KirinPairCandidateResult {
    KIRIN_PAIR_CANDIDATE_REJECTED = 0,
    KIRIN_PAIR_CANDIDATE_SELECTED = 1,
    KIRIN_PAIR_CANDIDATE_CONTENDED = 2
};
uint8_t kirin_hypha_select_pair_candidate_with_intent(KirinHypha* handle, const char* instance_id, bool automatic);
// Called once on the same control thread immediately before a new pair replaces the old one.
typedef void (*KirinBeforePairSelection)(void*);
uint8_t kirin_hypha_select_pair_candidate_guarded(KirinHypha*, const char*, bool, void*, KirinBeforePairSelection);
#if defined(KIRIN_HYPHA_TEST_WALL_CLOCK)
void kirin_hypha_test_arm_auto_pair_contention(void);
uint8_t kirin_hypha_test_auto_pair_contention_state(void); // 1 armed, 2 contended, 3 fixture error
#endif
// Scope the automatic commit across all three synchronous candidate checks.
bool kirin_hypha_auto_pair_commit_begin(void);
bool kirin_hypha_auto_pair_commit_allowed(void);
void kirin_hypha_auto_pair_commit_end(void);
KirinPairPreview* kirin_hypha_pair_preview_create(KirinHypha*);
bool kirin_hypha_pair_preview_matches(KirinHypha*, const KirinPairPreview*);
bool kirin_hypha_pair_preview_request(const KirinPairPreview*);
bool kirin_hypha_pair_preview_poll(const KirinPairPreview*, KirinPairPreviewValue*);
void kirin_hypha_pair_preview_cancel(const KirinPairPreview*);
void kirin_hypha_pair_preview_destroy(KirinPairPreview*);
void kirin_hypha_pair_preview_shutdown(void);
#ifdef __cplusplus
}
#endif
#endif
