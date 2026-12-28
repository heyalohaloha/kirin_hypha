#pragma once
#include <cstdint>
#include <cmath>

namespace hypha::chain_timing
{
// Presentation only. Warnings, disappearance and a new pair bypass numeric pacing.
class FooterCadence
{
public:
    bool show (double now, std::uint64_t ticket, bool shown, bool known, bool caution) noexcept
    {
        if (!ready || !std::isfinite (now) || !std::isfinite (last) || now < last || now - last >= 0.333
            || ticket != scope || shown != visible || known != available || caution != alarm)
        {
            ready = true; last = now; scope = ticket; visible = shown; available = known; alarm = caution;
            return true;
        }
        return false;
    }
private:
    double last = 0.;
    std::uint64_t scope = 0;
    bool ready = false, visible = false, available = false, alarm = false;
};
}
