#pragma once
#include <cstdint>
namespace hypha::hybrid_vu
{
// Only the opening read needs a same-clock observation at or after reveal.
struct VuRevealReading
{
    void reset (std::uint64_t when) noexcept { opened = when; pending = true; }
    bool accepts (std::uint64_t when, bool coherent, bool feeding) noexcept
    {
        if (! coherent) return false;
        if (! pending) return true; // normal visible-motion path keeps its existing rules
        if (! feeding || when == 0 || opened == 0 || when < opened) return false;
        pending = false;
        return true;
    }
private:
    std::uint64_t opened = 0;
    bool pending = true;
};

struct VuFrameCadence
{
    // Leave a small probe margin without changing the native VBlank rule. This
    // is an injected-scheduler budget, not a timer or presentation guarantee.
    static constexpr int probeMs = 8, missingVblankMs = 20;
    static constexpr int injectedExtraProbeDelayMs = 4;
    static constexpr int nominalFallbackUpperMs = probeMs + missingVblankMs;
    static_assert (nominalFallbackUpperMs + injectedExtraProbeDelayMs <= 33);
    void reset (double now) noexcept { latest = now; }
    void displayed (double now) noexcept { if (now >= latest) latest = now; }
    bool needsFallback (double now) const noexcept { return now - latest >= missingVblankMs; }
private:
    double latest = 0.0;
};
}
