#include "ReferenceBoardObservation.h"
#include "ReferenceWatchMeters.h"
#include <array>
#include <cmath>
#include <limits>

namespace hypha::reference_audition
{
ReferenceBoardObservation::~ReferenceBoardObservation() { retire(); }

void ReferenceBoardObservation::retire() noexcept
{
    if (handle != nullptr) kirin_hypha_ref_board_v1_drop(handle);
    handle = nullptr;
    prior.reset();
}

void ReferenceBoardObservation::configure(Demand next, uint64_t nextLease, uint64_t nextInputEpoch,
                                          int nextRate, int nextChannels) noexcept
{
    const bool role = next.role == KIRIN_REF_BOARD_ROLE_C || next.role == KIRIN_REF_BOARD_ROLE_V;
    if (!role || !nextLease || !nextInputEpoch || nextRate < 8000 || nextRate > KIRIN_REF_BOARD_MAX_RATE
        || nextChannels < 1 || nextChannels > 2 || next.scope > 1 || next.mode > 2
        || (nextChannels == 1 && next.mode != 0))
        next = {};
    if (demand.page != next.page || demand.role != next.role || demand.scope != next.scope
        || demand.mode != next.mode || lease != nextLease || inputEpoch != nextInputEpoch
        || rate != nextRate || channels != nextChannels)
        retire();
    demand = next;
    lease = nextLease;
    inputEpoch = nextInputEpoch;
    rate = nextRate;
    channels = nextChannels;
}

void ReferenceBoardObservation::push(const float* pcm, int frames, const Proof& p, uint64_t discontinuity) noexcept
{
    // Bound both endpoints before subtraction or multiplication. No unknown clock or gain is repaired.
    constexpr auto limit = std::numeric_limits<int64_t>::max() / 4;
    if (!wanted() || demand.role != p.role || !pcm || frames < 1 || frames > 256 || !discontinuity
        || !p.owner || !p.clock || !p.timeline || !p.selection || !p.mapping || !p.gainEpoch
        || (p.clockKind != KIRIN_REF_BOARD_CLOCK_PROJECT && p.clockKind != KIRIN_REF_BOARD_CLOCK_RENDER)
        || p.hostStart < -limit || p.hostEnd > limit || p.hostEnd <= p.hostStart
        || p.sourceStart < 0 || p.sourceEnd > limit || p.sourceEnd <= p.sourceStart
        || p.hostEnd - p.hostStart != frames || p.sourceEnd - p.sourceStart != frames
        || !std::isfinite(p.linearGain) || p.linearGain <= 0.0f)
    { retire(); return; }

    if (prior && (lastDiscontinuity != discontinuity || prior->owner != p.owner || prior->clock != p.clock
            || prior->timeline != p.timeline || prior->selection != p.selection || prior->mapping != p.mapping
            || prior->gainEpoch != p.gainEpoch || prior->clockKind != p.clockKind
            || prior->linearGain != p.linearGain || prior->hostEnd != p.hostStart || prior->sourceEnd != p.sourceStart))
        retire();

    // The existing decoded samples are shared with the legacy Reference graph.
    // Never mutate them, infer a gain, or carry this scratch across pushes.
    std::array<float, 512> matched;
    const auto samples = size_t(frames * channels);
    for (size_t i = 0; i < samples; ++i)
    {
        const float value = pcm[i] * p.linearGain;
        if (!std::isfinite(value)) { retire(); return; }
        matched[i] = value;
    }
    if (!handle)
    {
        if (generation == std::numeric_limits<uint64_t>::max()) return;
        const KirinRefBoardConfig cfg { sizeof(KirinRefBoardConfig), KIRIN_REF_BOARD_V1,
            uint32_t(rate), uint32_t(channels), demand.scope, demand.mode, KIRIN_REF_BOARD_MASK_V1,
            0, ++generation };
        if (kirin_hypha_ref_board_v1_create(&cfg, &handle) != KIRIN_REF_BOARD_OK) return;
        sequence = 0;
    }
    if (sequence == std::numeric_limits<uint64_t>::max()) { retire(); return; }
    const KirinRefBoardInterval interval { sizeof(KirinRefBoardInterval), KIRIN_REF_BOARD_V1,
        uint32_t(rate), uint32_t(channels), demand.role, p.clockKind,
        generation, p.owner, p.clock, p.timeline, p.selection, p.mapping, p.gainEpoch, ++sequence,
        p.hostStart, p.hostEnd, p.sourceStart, p.sourceEnd };
    if (kirin_hypha_ref_board_v1_push(handle, matched.data(), samples, &interval) != KIRIN_REF_BOARD_OK)
    { retire(); return; }
    prior = p;
    lastDiscontinuity = discontinuity;
}

bool ReferenceBoardObservation::read(KirinRefBoardSummary& out) const noexcept
{
    out = {};
    if (!handle || !wanted()) return false;
    const KirinRefBoardReadRequest req { sizeof(KirinRefBoardReadRequest), KIRIN_REF_BOARD_V1,
        KIRIN_REF_BOARD_READ_SUMMARY, sizeof(KirinRefBoardSummary), generation, sequence };
    return kirin_hypha_ref_board_v1_read(handle, &req, &out) == KIRIN_REF_BOARD_OK;
}

bool ReferenceBoardObservation::readWatchMeters(ReferenceWatchMeterReceipt& out) const noexcept
{
    if (!handle || !wanted() || demand.role != KIRIN_REF_BOARD_ROLE_C) return false;
    const KirinRefBoardReadRequest summary { sizeof(KirinRefBoardReadRequest), KIRIN_REF_BOARD_V1,
        KIRIN_REF_BOARD_READ_SUMMARY, sizeof(KirinRefBoardSummary), generation, 0 };
    if (kirin_hypha_ref_board_v1_read(handle, &summary, &out.summary) != KIRIN_REF_BOARD_OK) return false;
    const auto published = out.summary.identity[7];
    if (!published) return false;
    const auto readPart = [&] (uint32_t kind, uint32_t bytes, void* destination) {
        const KirinRefBoardReadRequest exact { sizeof(KirinRefBoardReadRequest), KIRIN_REF_BOARD_V1,
            kind, bytes, generation, published };
        return kirin_hypha_ref_board_v1_read(handle, &exact, destination) == KIRIN_REF_BOARD_OK;
    };
    out.hasSpectrum = (out.summary.valid_bits & (1u << 5))
        && readPart(KIRIN_REF_BOARD_READ_FREQ, sizeof(out.spectrum), &out.spectrum);
    out.hasSpace = (out.summary.valid_bits & (1u << 7))
        && readPart(KIRIN_REF_BOARD_READ_SPACE, sizeof(out.space), &out.space);
    return true;
}
}
