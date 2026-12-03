#pragma once
#include "LiveCompareRing.h"
#include "../../../crates/kirin_hypha_ffi/include/kirin_hypha_w5.h"
#include "../../../crates/kirin_hypha_ffi/include/kirin_hypha_vu_calibration_ffi.h"
#include <cstring>

namespace hypha::live_compare
{
struct W5Selection {
    KirinW5Binding binding {};
    std::uint64_t ticket = 0, format = 0, floorGeneration = 0;
    std::int64_t floorEnd = 0;
};

inline bool sameSelection (KirinW5Binding a, std::uint64_t ticket, std::uint64_t format, const W5Selection& b) noexcept
{
    a.pre_floor = b.binding.pre_floor;
    return ticket == b.ticket && format == b.format
        && std::memcmp (&a, &b.binding, sizeof a) == 0;
}

inline void stampW5Pre (RingHeader& h, KirinHypha* engine, unsigned channels, unsigned pid)
{
    if (channels >= 1 && channels <= 2 && pid != 0
        && kirin_hypha_get_vu_calibration_locator (engine, h.w5Project, sizeof h.w5Project,
                                                   h.w5Instance, sizeof h.w5Instance))
    {
        h.w5Process.store (pid, std::memory_order_relaxed);
        h.w5Channels.store (channels, std::memory_order_release);
    }
}
}
