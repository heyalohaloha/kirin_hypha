#pragma once
#include "AudibleRate.h"
#include <cmath>
#include <cstdint>
namespace hypha::signal_measure
{
// The host's rate in whole samples, or 0 if it is none that Hypha knows.
inline std::uint32_t exactOutputRate (double rate) noexcept
{
    return std::isfinite (rate) && rate >= 8000. && rate <= 384000. && std::floor (rate) == rate
        ? static_cast<std::uint32_t> (rate) : 0u;
}
// Serial audio-owner state. The final muted block stays zero; the next block
// starts at zero and reaches unity after 20 ms, even across rate changes.
class PostReturnFade
{
public:
    void muted() noexcept { remaining = 0.02; }
    bool active() const noexcept { return remaining > 0.; }
    template <typename Audio>
    bool pass (Audio& audio, std::uint32_t rate) noexcept
    {
        // The host's rate can be unknown for a while. Counted as the highest one the
        // rise takes longer, never less than 20 ms, and it still ends.
        if (rate < 8000 || rate > 384000) rate = 384000;
        if (remaining <= 0.) return true;
        // An empty/unusable callback carries no audible sample and cannot spend the rise.
        if (audio.getNumChannels() < 1 || audio.getNumSamples() <= 0) return true;
        const auto step = 1. / static_cast<double> (rate);
        for (int n = 0; n < audio.getNumSamples() && remaining > 0.; ++n)
        {
            const auto phase = (0.02 - remaining) / 0.02;
            const auto gain = 0.5 - 0.5 * std::cos (3.14159265358979323846 * phase);
            for (int ch = 0; ch < audio.getNumChannels(); ++ch)
                audio.getWritePointer (ch)[n] = hypha::finiteAudibleSample (audio.getWritePointer (ch)[n] * static_cast<decltype (audio.getSample (ch, n))> (gain));
            remaining -= step;
            if (remaining <= 1e-12) remaining = 0.;
        }
        return true;
    }
private:
    double remaining = 0.;
};
}
