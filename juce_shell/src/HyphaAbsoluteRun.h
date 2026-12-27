#pragma once
#include <cstdint>

namespace hypha::absolute_run
{
enum class Order { stale, continuing, restart };

// Only a worker serial can announce a cut. Zero keeps the legacy endpoint and stop rules.
inline Order compare (std::uint32_t prior, std::int64_t end, std::uint32_t next,
                      std::int64_t incoming, bool sameLegacyScope) noexcept
{
    if (prior != next)
    {
        if (next == 0) return Order::stale;
        return prior == 0 || next - prior < 0x80000000u ? Order::restart : Order::stale;
    }
    return (prior != 0 || sameLegacyScope) && incoming < end ? Order::stale : Order::continuing;
}

// Only a measurement ends the wait. Repeated cuts advance the fence, not the deadline.
struct Warming
{
    std::uint32_t run = 0;
    double since = 0;
    bool active = false;
    bool held = false;

    bool rejects (std::uint32_t next) const noexcept
    {
        return run && compare (run, 0, next, 0, false) == Order::stale;
    }

    void observe (std::uint32_t measured, std::uint32_t next, double now) noexcept
    {
        if (next && (rejects (next) || compare (measured, 0, next, 0, false) != Order::restart))
            return;
        if (! active) since = now;
        active = true;
        if (next) run = next;
    }

    bool expire (double now) noexcept
    {
        if (! active || held || now - since < 700.0) return false;
        held = true;
        return true;
    }
};
}
