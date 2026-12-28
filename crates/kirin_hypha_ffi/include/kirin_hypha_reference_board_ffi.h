#ifndef KIRIN_HYPHA_REFERENCE_BOARD_FFI_H
#define KIRIN_HYPHA_REFERENCE_BOARD_FFI_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct KirinRefBoardHandle KirinRefBoardHandle;
enum {
    KIRIN_REF_BOARD_V1 = 1,
    KIRIN_REF_BOARD_OK = 0, KIRIN_REF_BOARD_UNREADY = 1, KIRIN_REF_BOARD_STALE = 2,
    KIRIN_REF_BOARD_INVALID = -1, KIRIN_REF_BOARD_WRONG_ABI = -2, KIRIN_REF_BOARD_WRONG_THREAD = -3,
    KIRIN_REF_BOARD_READ_SUMMARY = 0, KIRIN_REF_BOARD_READ_FREQ = 1, KIRIN_REF_BOARD_READ_SPACE = 2,
    KIRIN_REF_BOARD_ROLE_C = 1, KIRIN_REF_BOARD_ROLE_V = 2,
    KIRIN_REF_BOARD_CLOCK_PROJECT = 1, KIRIN_REF_BOARD_CLOCK_RENDER = 2,
    KIRIN_REF_BOARD_MASK_V1 = 255,
    KIRIN_REF_BOARD_MAX_RATE = 384000
};

typedef struct KirinRefBoardConfig {
    uint32_t size, version, rate, channels, scope, mode, mask, reserved;
    uint64_t generation;
} KirinRefBoardConfig;

typedef struct KirinRefBoardInterval {
    uint32_t size, version, rate, channels, role, clock_kind;
    uint64_t generation, owner, clock_id, timeline_epoch, selection, mapping, gain_epoch, sequence;
    // Signed [start,end); source is the separate mapped host-rate grid.
    int64_t host_start, host_end, source_start, source_end;
} KirinRefBoardInterval;

typedef struct KirinRefBoardReadRequest {
    uint32_t size, version, kind, out_bytes;
    uint64_t generation, sequence; // sequence 0 asks for current summary only
} KirinRefBoardReadRequest;

typedef struct KirinRefBoardWindow {
    int64_t host_start, host_end, source_start, source_end, filter_origin_host;
} KirinRefBoardWindow;

typedef struct KirinRefBoardSummary {
    // generation/owner/clock/timeline/selection/mapping/gain/sequence
    uint64_t identity[8], observed_frames;
    uint32_t format[6]; // rate/channels/role/clock-kind/scope/mode
    uint32_t valid_bits, scalar_bits, warm_cells, warm_flags, balance_state, reserved;
    // Each slot is usable only when its validity bit is set.
    KirinRefBoardWindow windows[9]; // VU/LUFS-S/TP/PSR/Crest/FREQ/LUFS-I/SPACE/MonoSum
    // VU-L/VU-R/LUFS-S/TP/PSR/Crest/LUFS-I/Correlation/Balance/Mono Hz/FFT energy
    double scalars[11];
} KirinRefBoardSummary;

typedef struct KirinRefBoardSpectrum {
    float bins[256], min_hz, max_hz;
    uint32_t aperture, fft_size;
} KirinRefBoardSpectrum;

typedef struct KirinRefBoardSpace {
    uint32_t mono_mask, density_valid;
    float mono[32];
    uint8_t density[625], reserved[3];
} KirinRefBoardSpace;

// Allocation, use, and release belong to one observation worker only.
// Inputs are initialized, aligned, readable, and do not overlap any output.
// Outputs are aligned and writable; never consume them on nonzero status.
int32_t kirin_hypha_ref_board_v1_create(const KirinRefBoardConfig*, KirinRefBoardHandle**);
int32_t kirin_hypha_ref_board_v1_push(KirinRefBoardHandle*, const float*, size_t, const KirinRefBoardInterval*);
int32_t kirin_hypha_ref_board_v1_read(const KirinRefBoardHandle*, const KirinRefBoardReadRequest*, void*);
int32_t kirin_hypha_ref_board_v1_reset(KirinRefBoardHandle*, const KirinRefBoardConfig*, uint64_t);
void kirin_hypha_ref_board_v1_drop(KirinRefBoardHandle*);

#ifdef __cplusplus
}
static_assert(sizeof(KirinRefBoardConfig) == 40);
static_assert(sizeof(KirinRefBoardInterval) == 120);
static_assert(sizeof(KirinRefBoardReadRequest) == 32);
static_assert(sizeof(KirinRefBoardSummary) == 568);
static_assert(sizeof(KirinRefBoardSpectrum) == 1040);
static_assert(sizeof(KirinRefBoardSpace) == 764);
#endif
#endif
