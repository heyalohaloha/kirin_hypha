#pragma once
#include <stdbool.h>
#include <stddef.h>
#include "kirin_hypha_channels.h"

#ifdef __cplusplus
extern "C" {
#endif
typedef struct { char project[65], instance[65]; } KirinW5Locator;
typedef struct {
    uint64_t host_incarnation[2], binding_revision, pre_owner[2], post_owner[2], claim;
    uint32_t rate, channels;
    uint64_t pre_floor;
} KirinW5Binding;

typedef struct {
    uint64_t ring_incarnation, first_sample, end_sample, capture_epoch, callback_id;
} KirinAcceptedWatchRange;
typedef struct {
    uint64_t owner[2], generation, first_serial, last_serial;
    int64_t start, end;
} KirinW5PreCoverage;
typedef struct {
    uint64_t generation, serial, floor_generation;
    int64_t floor_end, start, end;
} KirinW5PreInterval;
bool kirin_hypha_w5_covers_pre(const KirinW5Binding*, const KirinW5PreCoverage*, const KirinW5PreInterval*);
typedef struct {
    KirinW5Binding binding;
    uint64_t pre_owner[2], pre_run, local_run, clock_revision, format_generation, post_ticket;
    int64_t project_start, pre_processing_start;
    uint32_t rate, channels;
    uint64_t pre_pdc_generation, post_pdc_generation;
} KirinW5MeterReceipt;
typedef void (*KirinWatchFlush)(void*);
typedef bool (*KirinWatchSupply)(void*, const KirinW5MeterReceipt*);
typedef void (*KirinWatchRun)(void*, KirinAcceptedWatchRange, KirinWatchFlush, KirinWatchSupply, void*);
bool kirin_hypha_push_w5(KirinHypha*, const float*, size_t, uint32_t,
                        uint64_t, KirinWatchRun, void*);

bool kirin_hypha_w5_admits(const KirinHypha*, const KirinW5Binding*, const KirinW5Binding*,
                          uint64_t, uint64_t, uint64_t);
bool kirin_hypha_prepare_w5_binding(KirinHypha*, const KirinW5Locator*,
    uint64_t, uint64_t, uint32_t, uint32_t, uint64_t, KirinW5Binding*);

typedef struct {
    double values[4]; /* M, S, TP, CREST; mask is the authority for each slot */
    uint64_t measurement_epoch, meter_generation, observed_frames, binding_revision, post_ticket, pre_generation;
    uint64_t pre_pdc_generation, post_pdc_generation;
    uint32_t remaining_ms;
    uint8_t mask, reserved[3];
} KirinW5LevelDelta;
bool kirin_hypha_poll_w5_level_delta(const KirinHypha*, const KirinW5Binding*,
    uint64_t post_ticket, uint64_t measurement_epoch, uint64_t meter_generation,
    uint64_t observed_frames, KirinW5LevelDelta*);
bool kirin_hypha_poll_w5_level_delta_watch(const KirinHypha*, const KirinW5Binding*,
    uint64_t post_ticket, uint64_t measurement_epoch, uint64_t meter_generation,
    uint64_t observed_frames, KirinW5LevelDelta*, int64_t* endpoint);
#ifdef __cplusplus
}
#endif
