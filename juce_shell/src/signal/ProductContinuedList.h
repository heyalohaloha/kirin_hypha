#pragma once
#include "ProductEvidenceGrace.h"

// A continued AUTO list keeps the choice it was accepted with until the list itself ends. Between two items no
// take is owned for a few ticks. Judged then, the running list looked like one that cannot be continued: its
// request changed, and that ended the measurement (Sonar, 2026-12-27).
namespace hypha::signal_product
{
class ContinuedList
{
    std::uint64_t run {}, aliveAt {};
public:
    void accepted (std::uint64_t list, std::uint64_t now) noexcept { run = list; aliveAt = now; }
    // running: a take is owned now. ended: finished, interrupted, or its file is closed.
    bool holds (std::uint64_t list, bool running, bool ended, std::uint64_t now) noexcept
    {
        if (run == 0) return false;
        if (list == run && ! ended)
        {
            if (running) aliveAt = now;
            if (running || ! evidenceExpired (now, aliveAt, inFlightGraceNs)) return true;
        }
        run = 0;
        return false;
    }
};
}
