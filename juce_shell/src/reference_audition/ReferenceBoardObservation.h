#pragma once
#include "kirin_hypha_reference_board_ffi.h"
#include <optional>

namespace hypha::reference_audition
{
class ReferenceBoardObservation final
{
public:
    struct Demand
    {
        uint64_t page = 0;  // explicit board page epoch, never an ordinary Reference repaint
        uint32_t role = 0, scope = 0, mode = 0;
    };
    struct Proof
    {
        uint64_t owner = 0, clock = 0, timeline = 0, selection = 0, mapping = 0, gainEpoch = 0;
        uint32_t clockKind = 0, role = 0;
        // Exact contiguous paired host and mapped source bounds; all samples used this gain.
        int64_t hostStart = 0, hostEnd = 0, sourceStart = 0, sourceEnd = 0;
        float linearGain = 0;
    };
    ReferenceBoardObservation() = default;
    ReferenceBoardObservation(const ReferenceBoardObservation&) = delete;
    ReferenceBoardObservation& operator=(const ReferenceBoardObservation&) = delete;
    ~ReferenceBoardObservation();
    void configure(Demand, uint64_t lease, uint64_t inputEpoch, int rate, int channels) noexcept;
    void retire() noexcept;
    void push(const float*, int frames, const Proof&, uint64_t discontinuity) noexcept;
    bool wanted() const noexcept { return demand.page != 0; }
    bool sameDemand(Demand now) const noexcept
    { return now.page == demand.page && now.role == demand.role && now.scope == demand.scope && now.mode == demand.mode; }
    // Only the worker may read. No state survives the worker, much less the page.
    bool read(KirinRefBoardSummary&) const noexcept;

private:
    Demand demand {};
    KirinRefBoardHandle* handle = nullptr;
    uint64_t lease = 0, inputEpoch = 0, generation = 0, sequence = 0, lastDiscontinuity = 0;
    int rate = 0, channels = 0;
    std::optional<Proof> prior;
};
}
