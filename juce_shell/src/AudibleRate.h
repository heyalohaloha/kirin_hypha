#pragma once
#include <cmath>
namespace hypha
{
// Owner-thread state, at configuration time only. Missing format metadata is
// not an audio sample fault and must not make a pending gain return stall.
class AudibleRate
{
public:
    double update (double rate) noexcept
    {
        if (std::isfinite (rate) && rate >= 8000.0 && rate <= 384000.0) known = rate;
        return known;
    }
    double value() const noexcept { return known; }
private:
    double known = 48000.0;
};
template<class Sample> inline Sample finiteAudibleSample (Sample value) noexcept
{ return std::isfinite (value) ? value : Sample {}; }

// Selected, already-authorized attenuation path only. No normal bypass/offline write.
template<class Audio, class Gain> inline void applyFiniteAudibleGain (Audio& buffer, Gain gain) noexcept
{
    for (int channel = 0; channel < buffer.getNumChannels(); ++channel)
    {
        auto* out = buffer.getWritePointer (channel);
        for (int frame = 0; frame < buffer.getNumSamples(); ++frame)
            out[frame] = finiteAudibleSample (out[frame] * gain);
    }
}
}
